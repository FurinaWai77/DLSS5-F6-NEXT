#include "GimiConfig.h"
#include "GimiHostConfig.h"
#include "GimiSelection.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>

namespace gimi
{
std::string LowerAscii(std::string_view v)
{
    std::string result(v);
    for (char& c : result)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    return result;
}

std::string Trim(std::string_view v)
{
    const auto a = v.find_first_not_of(" \t\r\n");
    if (a == v.npos) return {};
    return std::string(v.substr(a, v.find_last_not_of(" \t\r\n") - a + 1));
}

std::string PathUtf8(const std::filesystem::path& path)
{
    // Works with both C++17 std::string and C++20 std::u8string paths.
    const auto utf8 = path.generic_u8string();
    return std::string(utf8.begin(), utf8.end());
}

static constexpr std::size_t MaxPackages = 64;
static constexpr std::size_t MaxLibraries = 16;

static std::vector<std::filesystem::path> ParsePathList(std::string_view value, std::size_t maxPaths, std::size_t maxBytes)
{
    std::vector<std::filesystem::path> paths;
    if (value.size() > maxBytes || value.find_first_of("\r\n\0", 0, 3) != value.npos) return paths;
    for (;;)
    {
        const auto delimiter = value.find('|');
        const auto path = Trim(value.substr(0, delimiter));
        if (path.empty() || paths.size() == maxPaths) return {};
        paths.push_back(std::filesystem::u8path(path));
        if (delimiter == value.npos) return paths;
        value.remove_prefix(delimiter + 1);
    }
}

std::vector<std::filesystem::path> ParsePackagePaths(std::string_view value)
{
    return ParsePathList(value, MaxPackages, 16384);
}

const char* MakeSelectionLoadRequest(const runtime::Selection& selection, HostGraphicsApi api, LoadRequest& output)
{
    const bool package = selection.PackageMode();
    if (api == HostGraphicsApi::Dx12 && (!package || !selection.importRoot.empty()))
        return "DX12 mesh requires whole-package mode without a legacy user-state import.";
    LoadRequest request;
    request.hostApi = api;
    request.packages = ParsePackagePaths(selection.ini);
    if (request.packages.empty()) return "Select nonempty MOD files or directories separated by |.";
    if (request.packages.size() > 1 && !package) return "Leave Components blank for multiple MOD packages.";
    if (selection.hostRoot.size() > 32768 || selection.namespaceRoot.size() > 32768 ||
        selection.modsRoot.size() > 32768 || selection.importRoot.size() > 32768) return "MI root path is too long.";
    request.hostRoot = std::filesystem::u8path(selection.hostRoot);
    request.namespaceRoot = std::filesystem::u8path(selection.namespaceRoot);
    request.modsRoot = std::filesystem::u8path(selection.modsRoot);
    if (!selection.libraries.empty())
    {
        request.libraries = ParsePathList(selection.libraries, MaxLibraries, 32768);
        if (request.libraries.empty() || std::any_of(request.libraries.begin(), request.libraries.end(),
                [](const auto& path) { return !path.is_absolute(); }))
            return "Select 1-16 explicit absolute library INI paths separated by |.";
    }
    output = std::move(request);
    return nullptr;
}

std::string SectionName(std::string_view name, std::string_view ns)
{
    const auto n = LowerAscii(name);
    // These prefixes are language categories, not heuristics for MOD identity.
    constexpr std::string_view prefixes[] = {"textureoverride", "shaderoverride", "shaderregex",
        "commandlist", "customshader", "resource", "include", "key", "preset"};
    if (!ns.empty())
        for (auto prefix : prefixes)
            if (n.compare(0, prefix.size(), prefix) == 0)
            {
                // Explicit category\namespace\name is already canonical.
                // Never prepend the caller namespace to an absolute reference.
                if (n.size() > prefix.size() && n[prefix.size()] == '\\') return n;
                return std::string(prefix) + "\\" + LowerAscii(ns) + "\\" + n.substr(prefix.size());
            }
    return n;
}

std::string VariableName(std::string_view name, std::string_view ns)
{
    if (ns.empty() || name.size() < 2 || name[1] == '\\') return LowerAscii(name);
    return "$\\" + LowerAscii(ns) + "\\" + LowerAscii(name.substr(1));
}

const std::filesystem::path* Config::RootFor(const std::filesystem::path& file) const
{
    const auto key = LowerAscii(PathUtf8(file));
    for (const auto& known : files)
        if (LowerAscii(PathUtf8(known.path)) == key) return &known.packageRoot;
    return nullptr;
}

bool Config::IsSelectedPackage(const std::filesystem::path& origin) const
{
    const auto key = LowerAscii(PathUtf8(origin));
    return std::any_of(selectedRoots.begin(), selectedRoots.end(), [&](const auto& selected) {
        return LowerAscii(PathUtf8(selected)) == key;
    });
}

namespace
{
struct LoadFailure { Diagnostic diagnostic; };
[[noreturn]] void Fail(DiagnosticCode code, const SourceLocation& at, std::string message)
{
    throw LoadFailure{{code, at, std::move(message)}};
}

std::string PathKey(const std::filesystem::path& p) { return LowerAscii(PathUtf8(p)); }

// Deliberately limited to the upstream '*'/'?' filename glob subset.
// Unsupported bracket/escape syntax is rejected instead of changing meaning.
bool Glob(std::string_view pattern, std::string_view name)
{
    const auto p = LowerAscii(pattern), n = LowerAscii(name);
    std::size_t i = 0, j = 0, star = std::string::npos, retry = 0;
    while (j < n.size())
    {
        if (i < p.size() && (p[i] == '?' || p[i] == n[j])) { ++i; ++j; }
        else if (i < p.size() && p[i] == '*') { star = i++; retry = j; }
        else if (star != std::string::npos) { i = star + 1; j = ++retry; }
        else return false;
    }
    while (i < p.size() && p[i] == '*') ++i;
    return i == p.size();
}

std::filesystem::path IniPath(std::string value)
{
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
        value = value.substr(1, value.size() - 2);
    std::replace(value.begin(), value.end(), '\\', '/');
    return std::filesystem::u8path(value);
}

// Reject malformed UTF-8 rather than interpreting an ANSI filename differently.
bool Utf8(std::string_view s)
{
    for (std::size_t i = 0; i < s.size();)
    {
        const auto a = static_cast<unsigned char>(s[i++]);
        if (a < 0x80) { if (!a) return false; continue; }
        unsigned count = 0, cp = 0, minimum = 0;
        if (a >= 0xc2 && a <= 0xdf) { count = 1; cp = a & 31; minimum = 0x80; }
        else if (a >= 0xe0 && a <= 0xef) { count = 2; cp = a & 15; minimum = 0x800; }
        else if (a >= 0xf0 && a <= 0xf4) { count = 3; cp = a & 7; minimum = 0x10000; }
        else return false;
        if (count > s.size() - i) return false;
        while (count--)
        {
            const auto b = static_cast<unsigned char>(s[i++]);
            if ((b & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (b & 63);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}

bool Contains(const std::filesystem::path& root, const std::filesystem::path& file)
{
    auto a = root.begin(), b = file.begin();
    for (; a != root.end(); ++a, ++b)
        if (b == file.end() || PathKey(*a) != PathKey(*b)) return false;
    return true;
}

class Loader
{
    const LoadRequest& request_;
    std::shared_ptr<Config> config_ = std::make_shared<Config>();
    std::set<std::string> seen_;
    std::map<std::string, std::size_t> sections_;
    struct Exclusion { std::string packageRoot, pattern; };
    std::vector<Exclusion> excludes_;
    std::filesystem::path activeRoot_, namespaceRoot_, modsRoot_;
    struct Package
    {
        std::filesystem::path root;
        std::vector<std::filesystem::path> files;
        bool admitted = false;
    };
    std::vector<Package> packages_;
    std::vector<std::string> hostExcludes_;
    std::uint64_t bytes_ = 0;
    std::uint32_t entries_ = 0, directoryEntries_ = 0;
    struct Include { ConfigEntry entry; std::filesystem::path directory, packageRoot; };
    std::map<std::string, std::vector<Include>> pendingIncludes_;
    std::map<std::string, std::vector<std::pair<std::string, SourceLocation>>> edges_;

    bool HostExcludes(const std::filesystem::path& name) const
    {
        const auto filename = PathUtf8(name);
        return std::any_of(hostExcludes_.begin(), hostExcludes_.end(), [&](const auto& pattern) {
            return Glob(pattern, filename);
        });
    }

    bool HasDiscoverableIni(const std::filesystem::path& directory) const
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        std::uint32_t scanned = 0;
        for (fs::recursive_directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end && scanned < request_.limits.directoryEntries; it.increment(ec), ++scanned)
        {
            const auto status = it->symlink_status(ec);
            if (ec) return false;
            if (HostExcludes(it->path().filename()) || fs::is_symlink(status))
                it.disable_recursion_pending();
            else if (fs::is_regular_file(status) && LowerAscii(PathUtf8(it->path().extension())) == ".ini")
                return true;
            else if (static_cast<unsigned>(it.depth()) + 1 >= request_.limits.includeDepth)
                it.disable_recursion_pending();
        }
        return false;
    }

    std::filesystem::path Resolve(const std::filesystem::path& p, const SourceLocation& at)
    {
        const auto resolved = std::filesystem::weakly_canonical(p.is_absolute() ? p : activeRoot_ / p);
        auto r = activeRoot_.begin(), t = resolved.begin();
        for (; r != activeRoot_.end(); ++r, ++t)
            if (t == resolved.end() || PathKey(*r) != PathKey(*t))
                Fail(DiagnosticCode::Unsupported, at, "Dependency escapes the selected package root");
        return resolved;
    }

    void Recursive(const std::filesystem::path& path, const SourceLocation& at, unsigned depth)
    {
        if (depth > request_.limits.includeDepth)
            Fail(DiagnosticCode::Limit, at, "Recursive include depth exceeded");
        const auto dir = Resolve(path, at);
        if (!std::filesystem::is_directory(dir))
            Fail(DiagnosticCode::MissingDependency, at, "Recursive include directory not found: " + PathUtf8(dir));
        std::vector<std::filesystem::path> files, dirs;
        for (const auto& e : std::filesystem::directory_iterator(dir))
        {
            if (++directoryEntries_ > request_.limits.directoryEntries)
                Fail(DiagnosticCode::Limit, at, "Recursive directory entry limit exceeded");
            const auto filename = PathUtf8(e.path().filename());
            if (std::any_of(excludes_.begin(), excludes_.end(), [&](const auto& x) { return x.packageRoot == PathKey(activeRoot_) && Glob(x.pattern, filename); }))
                continue;
            // Do not follow directory aliases; selected files still pass Resolve.
            if (e.is_symlink()) Fail(DiagnosticCode::Unsupported, at, "Recursive include contains a symbolic link");
            if (e.is_directory()) dirs.push_back(e.path());
            else if (LowerAscii(PathUtf8(e.path().extension())) == ".ini") files.push_back(e.path());
        }
        const auto less = [](const auto& a, const auto& b) { return PathKey(a) < PathKey(b); };
        std::sort(files.begin(), files.end(), less);
        std::sort(dirs.begin(), dirs.end(), less);
        for (const auto& f : files) Read(f, false, at, depth + 1);
        for (const auto& d : dirs) Recursive(d, at, depth + 1);
    }

    void Read(const std::filesystem::path& path, bool main, const SourceLocation& from, unsigned depth, bool dependency = true)
    {
        if (depth > request_.limits.includeDepth) Fail(DiagnosticCode::Limit, from, "Include depth exceeded");
        const auto file = Resolve(path, from);
        const auto key = PathKey(file);
        if (dependency) edges_[PathKey(from.file)].push_back({key, from});
        if (seen_.count(key))
        {
            // Same file under different admission roots would give its includes
            // and resources ambiguous authority. Do not let load order choose.
            const auto* originalRoot = config_->RootFor(file);
            if (!originalRoot || PathKey(*originalRoot) != PathKey(activeRoot_))
                Fail(DiagnosticCode::Unsupported, from, "Library file has conflicting package roots: " + PathUtf8(file));
            return; // upstream includes a physical path once
        }
        if (config_->files.size() >= request_.limits.files) Fail(DiagnosticCode::Limit, from, "INI file limit exceeded");
        if (!std::filesystem::is_regular_file(file))
            Fail(DiagnosticCode::MissingDependency, from, "INI not found: " + PathUtf8(file));
        const auto size = std::filesystem::file_size(file);
        if (size > request_.limits.bytes - bytes_) Fail(DiagnosticCode::Limit, from, "INI byte budget exceeded");
        bytes_ += size;
        std::ifstream stream(file, std::ios::binary);
        if (!stream) Fail(DiagnosticCode::Io, from, "Cannot open INI: " + PathUtf8(file));
        std::string text(static_cast<std::size_t>(size), '\0');
        if ((size && !stream.read(text.data(), static_cast<std::streamsize>(size))) ||
            stream.peek() != std::char_traits<char>::eof())
            Fail(DiagnosticCode::Io, from, "INI changed or incomplete read: " + PathUtf8(file));
        if (text.compare(0, 3, "\xef\xbb\xbf") == 0) text.erase(0, 3);
        if (!Utf8(text)) Fail(DiagnosticCode::Unsupported, {file, 1}, "INI encoding must be valid UTF-8 (optional BOM); UTF-16/ANSI unsupported");
        seen_.insert(key);
        // Namespace identity and filesystem authority are distinct. An explicit
        // original XXMI base preserves real cross-file canonical names without
        // permitting this MOD to read outside its selected package sandbox.
        const auto& namespaceBase = namespaceRoot_.empty() ? activeRoot_ : namespaceRoot_;
        if (!Contains(namespaceBase, file) && (modsRoot_.empty() || !config_->IsSelectedPackage(activeRoot_)))
            Fail(DiagnosticCode::Unsupported, from, "INI lies outside the explicit namespace root: " + PathUtf8(file));
        const auto sourceRelative = std::filesystem::relative(file, namespaceBase);
        if (sourceRelative.empty()) Fail(DiagnosticCode::Unsupported, from, "INI namespace cannot be relative to the host volume");
        auto relative = PathUtf8(sourceRelative);
        std::replace(relative.begin(), relative.end(), '/', '\\');
        const bool hostFile = !config_->host.rootIni.empty() && PathKey(file) == PathKey(config_->host.rootIni);
        ParseText(file, text, main && (namespaceRoot_.empty() || hostFile) ? "" : relative, main, hostFile, false);
    }

    void ParseText(const std::filesystem::path& file, std::string_view text, std::string ns, bool main, bool hostFile, bool rulesOnly)
    {
        std::size_t current = static_cast<std::size_t>(-1);
        bool preamble = true;
        std::uint32_t number = 0;
        for (std::size_t start = 0; start < text.size();)
        {
            const auto end = text.find('\n', start);
            const auto length = (end == text.npos ? text.size() : end) - start;
            SourceLocation at{file, ++number};
            if (length > request_.limits.lineBytes) Fail(DiagnosticCode::Limit, at, "INI line byte limit exceeded");
            auto line = Trim(std::string_view(text).substr(start, length));
            start = end == text.npos ? text.size() : end + 1;
            if (line.empty() || line.front() == ';') continue;
            if (line.front() == '[')
            {
                const auto close = line.find(']');
                if (close == line.npos || !Trim(std::string_view(line).substr(close + 1)).empty())
                    Fail(DiagnosticCode::InvalidSyntax, at, "Malformed section header (inline comments unsupported)");
                const auto name = Trim(std::string_view(line).substr(1, close - 1));
                if (name.empty()) Fail(DiagnosticCode::InvalidSyntax, at, "Empty section name");
                const auto canonical = SectionName(name, ns);
                if (rulesOnly && canonical != "constants" && !canonical.starts_with("key") && !canonical.starts_with("textureoverride"))
                    Fail(DiagnosticCode::Unsupported, at, "Built-in rules only admit Constants, Key and TextureOverride sections");
                auto existing = sections_.find(canonical);
                // Global Constants/Present sections append, with entry-specific namespace.
                const bool global = canonical == LowerAscii(name);
                if (existing != sections_.end() && !(global && !ns.empty() && (canonical == "constants" || canonical == "present")))
                    Fail(DiagnosticCode::Unsupported, at, "Duplicate section: " + canonical);
                if (existing != sections_.end()) current = existing->second;
                else
                {
                    if (config_->sections.size() >= request_.limits.sections)
                        Fail(DiagnosticCode::Limit, at, "Section limit exceeded");
                    current = config_->sections.size();
                    sections_.emplace(canonical, current);
                    config_->sections.push_back({at, name, ns, canonical, {}});
                }
                config_->sections[current].declarations.push_back(at);
                preamble = false;
                continue;
            }
            const auto equal = line.find('=');
            ConfigEntry entry{at, ns, line, LowerAscii(Trim(std::string_view(line).substr(0, equal))),
                equal == line.npos ? "" : Trim(std::string_view(line).substr(equal + 1)), equal != line.npos};
            if (preamble)
            {
                if (entry.key != "namespace" || !entry.hasEquals)
                    Fail(DiagnosticCode::Unsupported, at, "Unsupported INI preamble (only namespace is implemented)");
                // The real d3dx_patch.ini explicitly clears its inherited file
                // namespace. Empty is a meaningful root namespace, not missing
                // syntax. Duplicate-section rules still apply unchanged.
                if (hostFile && !entry.value.empty())
                    Fail(DiagnosticCode::Unsupported, at, "Original host root must have the global namespace");
                ns = entry.value;
                continue;
            }
            if (++entries_ > request_.limits.entries) Fail(DiagnosticCode::Limit, at, "Entry limit exceeded");
            config_->sections[current].entries.push_back(entry);
            if (LowerAscii(config_->sections[current].name).compare(0, 7, "include") == 0)
            {
                if (!entry.hasEquals || entry.value.empty()) Fail(DiagnosticCode::InvalidSyntax, at, "Empty include directive");
                if (entry.key == "exclude_recursive")
                {
                    // Upstream reads the main [Include] excludes before recursion.
                    if (!main || LowerAscii(config_->sections[current].name) != "include" ||
                        entry.value.find_first_of("[]\\/") != std::string::npos)
                        Fail(DiagnosticCode::Unsupported, at, "Only root [Include] filename '*'/'?' exclusions are supported");
                    excludes_.push_back({PathKey(activeRoot_), entry.value});
                    if (hostFile) hostExcludes_.push_back(entry.value);
                }
                else if (entry.key == "user_config" && hostFile && LowerAscii(config_->sections[current].name) == "include")
                {
                    if (!config_->host.userConfig.empty())
                        Fail(DiagnosticCode::InvalidSyntax, at, "Duplicate host user_config authority");
                    config_->host.userConfig = Resolve(file.parent_path() / IniPath(entry.value), at);
                }
                else if (entry.key == "include" || entry.key == "include_recursive")
                    pendingIncludes_[config_->sections[current].canonicalName].push_back({entry, file.parent_path(), activeRoot_});
                else Fail(DiagnosticCode::Unsupported, at, "Unsupported include directive: " + entry.key);
            }
        }
        config_->files.push_back({file, ns, activeRoot_});
    }

    void CheckCycles(const std::string& file, std::map<std::string, unsigned>& colors, unsigned depth)
    {
        colors[file] = 1;
        for (const auto& edge : edges_[file])
        {
            if (colors[edge.first] == 1) Fail(DiagnosticCode::Cycle, edge.second, "Include cycle: " + edge.first);
            if (depth >= request_.limits.includeDepth) Fail(DiagnosticCode::Limit, edge.second, "Include dependency depth exceeded");
            if (!colors[edge.first]) CheckCycles(edge.first, colors, depth + 1);
        }
        colors[file] = 2;
    }

    void SelectPackages()
    {
        const auto directory = [](const auto& root) {
            const auto canonical = std::filesystem::weakly_canonical(std::filesystem::absolute(root));
            if (!std::filesystem::is_directory(canonical))
                Fail(DiagnosticCode::MissingDependency, {root, 1}, "Selected package directory not found");
            return canonical;
        };
        if (request_.packages.empty())
        {
            if (request_.root.empty() || request_.recursiveRoot != request_.files.empty())
                Fail(DiagnosticCode::InvalidSyntax, {request_.root, 1}, "Select either root INI files or an explicit recursive MOD directory");
            packages_.push_back({directory(request_.root), request_.files});
        }
        else
        {
            if (!request_.root.empty() || request_.recursiveRoot || !request_.files.empty() || request_.packages.size() > MaxPackages ||
                (request_.packages.size() > 1 && request_.hostRoot.empty()))
                Fail(DiagnosticCode::InvalidSyntax, {request_.packages.front(), 1}, "Multiple explicit MOD paths require one original host; do not mix selection styles");
            for (const auto& path : request_.packages)
            {
                if (path.empty() || (request_.packages.size() > 1 && !path.is_absolute()))
                    Fail(DiagnosticCode::InvalidSyntax, {path, 1}, "Select explicit absolute MOD paths");
                const auto full = std::filesystem::absolute(path);
                if (std::filesystem::is_directory(full)) packages_.push_back({directory(full), {}});
                else packages_.push_back({directory(full.parent_path()), {full.filename()}});
            }
        }
        if (packages_.size() == 1) config_->root = packages_.front().root;
        for (const auto& package : packages_)
        {
            for (const auto& selected : config_->selectedRoots)
                if (Contains(selected, package.root) || Contains(package.root, selected))
                    Fail(DiagnosticCode::InvalidSyntax, {package.root, 1}, "Selected MOD roots overlap");
            config_->selectedRoots.push_back(package.root);
        }
    }

    static bool RecursiveOrder(const Package* left, const Package* right)
    {
        const auto leftPath = left->files.empty() ? left->root : left->root / left->files.front();
        const auto rightPath = right->files.empty() ? right->root : right->root / right->files.front();
        auto lhs = leftPath.begin(), rhs = rightPath.begin();
        for (; lhs != leftPath.end() && rhs != rightPath.end(); ++lhs, ++rhs)
        {
            const bool lhsFile = !left->files.empty() && std::next(lhs) == leftPath.end();
            const bool rhsFile = !right->files.empty() && std::next(rhs) == rightPath.end();
            if (lhsFile != rhsFile) return lhsFile;
            const auto lhsKey = PathKey(*lhs), rhsKey = PathKey(*rhs);
            if (lhsKey != rhsKey) return lhsKey < rhsKey;
        }
        return lhs == leftPath.end() && rhs != rightPath.end();
    }

    bool AdmitHostPackages(const std::filesystem::path& container, const SourceLocation& from)
    {
        if (!modsRoot_.empty() && PathKey(container) != PathKey(modsRoot_)) return false;
        std::vector<Package*> selected;
        for (auto& package : packages_) if (Contains(container, package.root)) selected.push_back(&package);
        std::sort(selected.begin(), selected.end(), RecursiveOrder);
        const auto checkExcludes = [&](const auto& relative) {
            for (const auto& part : relative)
                for (const auto& pattern : hostExcludes_)
                    if (Glob(pattern, PathUtf8(part)))
                        Fail(DiagnosticCode::Unsupported, from, "Selected MOD is excluded by original host pattern: " + pattern);
        };
        for (auto* package : selected)
        {
            if (package->admitted)
                Fail(DiagnosticCode::InvalidSyntax, from, "Selected MOD belongs to multiple host recursive Includes");
            if (package->files.empty() && PathKey(container) == PathKey(package->root))
                Fail(DiagnosticCode::Unsupported, from, "Select MOD directories below the host recursive container, not the whole Mods container");
            activeRoot_ = package->root;
            checkExcludes(package->root.lexically_relative(container));
            const auto before = config_->files.size();
            if (package->files.empty()) Recursive(package->root, from, 0);
            else for (const auto& path : package->files)
            {
                const auto file = Resolve(path, {path, 1});
                checkExcludes(file.lexically_relative(package->root));
                Read(file, false, from, 0);
            }
            if (config_->files.size() == before)
                Fail(DiagnosticCode::MissingDependency, {package->root, 1}, "Selected MOD has no admitted INI after original exclusions");
            package->admitted = true;
        }
        return !selected.empty();
    }

    void ReadHost()
    {
        const auto& host = config_->host.rootIni;
        activeRoot_ = host.parent_path();
        Read(host, true, {host, 1}, 0, false);
        if (auto diagnostic = AdaptHostConfig(*config_, request_.hostApi)) throw LoadFailure{std::move(*diagnostic)};
    }

public:
    explicit Loader(const LoadRequest& request) : request_(request) {}

    std::shared_ptr<const Config> InlineRules(std::string_view name, std::string_view text)
    {
        const std::filesystem::path file = std::filesystem::path("F6-Builtin") / name;
        if (file.filename() != name || name.empty() || text.empty() || text.size() > request_.limits.bytes || !Utf8(text))
            Fail(DiagnosticCode::InvalidSyntax, {file, 1}, "Invalid built-in rule source");
        activeRoot_ = config_->root = file.parent_path();
        config_->selectedRoots.push_back(activeRoot_);
        ParseText(file, text, {}, true, false, true);
        return std::move(config_);
    }

    std::vector<std::filesystem::path> DiscoverHostModDirectories(runtime::Game game)
    {
        namespace fs = std::filesystem;
        if (game == runtime::Game::Unknown || !request_.hostRoot.is_absolute() || !request_.modsRoot.is_absolute()) return {};
        config_->host.rootIni = fs::weakly_canonical(request_.hostRoot);
        namespaceRoot_ = config_->host.rootIni.parent_path();
        ReadHost();
        if (config_->host.targetGame != game) return {};

        const auto container = fs::weakly_canonical(request_.modsRoot);
        const auto containerKey = PathKey(container);
        unsigned matchingIncludes = 0;
        for (const auto& section : pendingIncludes_)
            for (const auto& include : section.second)
                if (include.entry.key == "include_recursive" &&
                    PathKey(fs::weakly_canonical(include.directory / IniPath(include.entry.value))) == containerKey)
                    ++matchingIncludes;
        if (matchingIncludes != 1) return {};

        std::vector<fs::path> packages;
        std::error_code ec;
        for (fs::directory_iterator it(container, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec))
        {
            std::error_code statusError;
            if (fs::is_directory(it->symlink_status(statusError)) && !HostExcludes(it->path().filename()) &&
                HasDiscoverableIni(it->path()))
                packages.push_back(it->path());
        }
        std::sort(packages.begin(), packages.end(), [](const auto& left, const auto& right) {
            return PathKey(left) < PathKey(right);
        });
        return packages;
    }

    std::shared_ptr<const Config> Load()
    {
        SelectPackages();
        if (!request_.modsRoot.empty())
        {
            if (request_.hostRoot.empty() || !request_.modsRoot.is_absolute())
                Fail(DiagnosticCode::InvalidSyntax, {request_.modsRoot, 1}, "ModsRoot requires an original host and an absolute container path");
            modsRoot_ = std::filesystem::weakly_canonical(request_.modsRoot);
            for (const auto& package : packages_)
                if (!Contains(modsRoot_, package.root) || PathKey(modsRoot_) == PathKey(package.root))
                    Fail(DiagnosticCode::Unsupported, {package.root, 1}, "Select packages below ModsRoot");
        }
        if (!request_.namespaceRoot.empty())
        {
            if (!request_.namespaceRoot.is_absolute())
                Fail(DiagnosticCode::InvalidSyntax, {request_.namespaceRoot, 1}, "Namespace root must be an explicit absolute directory");
            namespaceRoot_ = std::filesystem::weakly_canonical(request_.namespaceRoot);
            if (!std::filesystem::is_directory(namespaceRoot_))
                Fail(DiagnosticCode::MissingDependency, {request_.namespaceRoot, 1}, "Namespace directory not found");
        }
        if (!request_.hostRoot.empty())
        {
            if (!request_.hostRoot.is_absolute())
                Fail(DiagnosticCode::InvalidSyntax, {request_.hostRoot, 1}, "HostRoot must be an explicit absolute original root INI");
            config_->host.rootIni = std::filesystem::weakly_canonical(request_.hostRoot);
            const auto hostDirectory = config_->host.rootIni.parent_path();
            if (!namespaceRoot_.empty() && PathKey(namespaceRoot_) != PathKey(hostDirectory))
                Fail(DiagnosticCode::InvalidSyntax, {request_.namespaceRoot, 1}, "NamespaceRoot must equal HostRoot's parent for authentic original names");
            namespaceRoot_ = hostDirectory;
            for (const auto& package : packages_)
                if ((modsRoot_.empty() && !Contains(hostDirectory, package.root)) || PathKey(hostDirectory) == PathKey(package.root))
                    Fail(DiagnosticCode::Unsupported, {package.root, 1}, "Select MODs below the original host directory, never the entire host root");
            ReadHost();
            if (config_->host.userConfig.empty()) config_->host.userConfig = hostDirectory / "d3dx_user.ini";
            for (const auto& package : packages_)
                for (const auto& pattern : hostExcludes_) excludes_.push_back({PathKey(package.root), pattern});
        }
        activeRoot_ = config_->root;
        if (request_.hostRoot.empty())
        {
            const auto& package = packages_.front();
            if (package.files.empty())
            {
                Recursive(config_->root, {config_->root, 1}, 0);
                if (config_->files.empty())
                    Fail(DiagnosticCode::MissingDependency, {config_->root, 1}, "Selected MOD directory contains no INI files");
            }
            else for (std::size_t index = 0; index < package.files.size(); ++index)
                Read(package.files[index], index == 0, {package.files[index], 1}, 0, false);
        }
        if (request_.libraries.size() > MaxLibraries)
            Fail(DiagnosticCode::Limit, {request_.root, 1}, "At most 16 explicit library INIs are supported");
        for (const auto& library : request_.libraries)
        {
            if (!library.is_absolute())
                Fail(DiagnosticCode::InvalidSyntax, {library, 1}, "Library INI must be an explicit absolute path");
            const auto file = std::filesystem::weakly_canonical(library);
            activeRoot_ = file.parent_path();
            // Imported roots have their real declared namespace, or the same
            // relative-path default as an ordinary included file. They do not
            // become a second unqualified root INI.
            Read(file, false, {file, 1}, 0, false);
        }
        // Upstream consumes Include sections in case-insensitive section order,
        // preserving duplicate directive order inside each section, in waves.
        while (!pendingIncludes_.empty())
        {
            auto wave = std::move(pendingIncludes_);
            pendingIncludes_.clear();
            for (const auto& section : wave)
                for (const auto& include : section.second)
                {
                    activeRoot_ = include.packageRoot;
                    const bool hostDirective = !config_->host.rootIni.empty() &&
                        PathKey(include.entry.source.file) == PathKey(config_->host.rootIni);
                    const auto target = include.directory / IniPath(include.entry.value);
                    const auto path = hostDirective && include.entry.key == "include_recursive" && !modsRoot_.empty()
                        ? std::filesystem::weakly_canonical(target) : Resolve(target, include.entry.source);
                    if (hostDirective && include.entry.key == "include_recursive")
                    {
                        const bool admitted = AdmitHostPackages(path, include.entry.source);
                        config_->host.settings.push_back({include.entry.source, "include", include.entry.key, include.entry.value,
                            admitted ? "original container narrowed to explicit MODs and original exclusions" :
                                "unselected recursive container; not enumerated or imported",
                            admitted ? HostSettingKind::Native : HostSettingKind::Inactive});
                    }
                    else if (hostDirective && include.entry.key == "include")
                    {
                        // Core Include chooses an explicit library file. Its
                        // parent is the authority for its own relative graph;
                        // the host parent never becomes a MOD resource sandbox.
                        for (const auto& package : packages_)
                            if (Contains(package.root, path) || Contains(path.parent_path(), package.root))
                                Fail(DiagnosticCode::Unsupported, include.entry.source, "Host explicit Include overlaps selected MOD authority; use its recursive ingress only");
                        config_->host.settings.push_back({include.entry.source, "include", include.entry.key, include.entry.value,
                            "explicit original library; separate parent sandbox and unchanged required graph", HostSettingKind::Native});
                        activeRoot_ = path.parent_path();
                        Read(path, false, include.entry.source, 0);
                    }
                    else if (include.entry.key == "include") Read(path, false, include.entry.source, 0);
                    else Recursive(path, include.entry.source, 0);
                }
        }
        if (!config_->host.rootIni.empty())
            for (const auto& package : packages_)
                if (!package.admitted)
                    Fail(DiagnosticCode::MissingDependency, {package.root, 1}, "No original include_recursive container admits the explicit selected MOD");
        std::map<std::string, unsigned> colors;
        for (const auto& file : config_->files)
            if (!colors[PathKey(file.path)]) CheckCycles(PathKey(file.path), colors, 0);
        return std::move(config_);
    }
};
} // namespace

LoadResult LoadConfig(const LoadRequest& request)
{
    try { return {Loader(request).Load(), {}}; }
    catch (const LoadFailure& e) { return {nullptr, {e.diagnostic}}; }
    catch (const std::exception& e) { return {nullptr, {{DiagnosticCode::Io, {request.root, 1}, e.what()}}}; }
}

LoadResult LoadInlineRules(std::string_view name, std::string_view text)
{
    try { return {Loader(LoadRequest{}).InlineRules(name, text), {}}; }
    catch (const LoadFailure& error) { return {nullptr, {error.diagnostic}}; }
    catch (const std::exception& error) { return {nullptr, {{DiagnosticCode::InvalidSyntax, {}, error.what()}}}; }
}

std::vector<std::filesystem::path> DiscoverHostModDirectories(const std::filesystem::path& hostRoot,
    const std::filesystem::path& modsRoot, runtime::Game game, HostGraphicsApi api)
{
    LoadRequest request;
    request.hostRoot = hostRoot;
    request.modsRoot = modsRoot;
    request.hostApi = api;
    try { return Loader(request).DiscoverHostModDirectories(game); }
    catch (const LoadFailure&) { return {}; }
    catch (const std::filesystem::filesystem_error&) { return {}; }
}
} // namespace gimi
