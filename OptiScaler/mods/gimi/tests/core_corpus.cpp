#include <mods/gimi/GimiPlan.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <iostream>

namespace
{
nlohmann::json Diagnostics(const std::vector<gimi::Diagnostic>& diagnostics)
{
    auto result = nlohmann::json::array();
    for (const auto& diagnostic : diagnostics)
        result.push_back({{"code", static_cast<unsigned>(diagnostic.code)},
            {"file", gimi::PathUtf8(diagnostic.source.file)}, {"line", diagnostic.source.line},
            {"message", diagnostic.message}});
    return result;
}
}

int main(int argumentCount, char** arguments)
{
    try
    {
        if (argumentCount != 2) throw std::runtime_error("Expected one UTF-8 request JSON file");
        std::ifstream stream(arguments[1], std::ios::binary);
        const auto input = nlohmann::json::parse(stream);
        gimi::LoadRequest request;
        request.root = std::filesystem::u8path(input.value("root", std::string{}));
        request.namespaceRoot = std::filesystem::u8path(input.value("namespaceRoot", std::string{}));
        request.hostRoot = std::filesystem::u8path(input.value("hostRoot", std::string{}));
        request.modsRoot = std::filesystem::u8path(input.value("modsRoot", std::string{}));
        request.recursiveRoot = input.value("recursiveRoot", false);
        request.bundledHost = request.externalScan = input.value("bundledHost", false);
        const auto api = input.value("graphicsApi", "dx11");
        if (api != "dx11" && api != "dx12") throw std::runtime_error("graphicsApi must be dx11 or dx12");
        request.hostApi = api == "dx12" ? gimi::HostGraphicsApi::Dx12 : gimi::HostGraphicsApi::Dx11;
        for (const auto& path : input.value("packages", std::vector<std::string>{}))
            request.packages.push_back(std::filesystem::u8path(path));
        if (request.packages.empty() && !request.recursiveRoot)
            for (const auto& file : input.value("files", std::vector<std::string>{"main.ini"}))
                request.files.push_back(std::filesystem::u8path(file));
        const auto loaded = gimi::LoadConfig(request);
        nlohmann::json result{{"loaded", static_cast<bool>(loaded)}, {"diagnostics", Diagnostics(loaded.diagnostics)},
            {"files", nlohmann::json::array()}, {"hostImported", false}, {"compiled", false}, {"executed", false}};
        if (loaded)
        {
            for (const auto& file : loaded.config->files)
                result["files"].push_back({{"path", gimi::PathUtf8(file.path)},
                    {"relative", gimi::PathUtf8(file.path.lexically_relative(request.root))},
                    {"namespace", file.nameSpace}, {"packageRoot", gimi::PathUtf8(file.packageRoot)}});
            result["sections"] = loaded.config->sections.size();
            result["hostImported"] = !loaded.config->host.rootIni.empty();
            result["hostTarget"] = static_cast<unsigned>(loaded.config->host.targetGame);
            gimi::CompileRequest compile;
            compile.config = loaded.config;
            compile.hostApi = request.hostApi;
            compile.package = input.value("package", false);
            compile.apmiConstantIdentity = loaded.config->host.targetGame == gimi::runtime::Game::AzurPromilia &&
                request.hostApi == gimi::HostGraphicsApi::Dx11;
            if (!compile.package) compile.entries = input.value("entries", std::vector<std::string>{"present"});
            const auto compiled = gimi::CompilePlan(compile);
            result["compiled"] = static_cast<bool>(compiled);
            result["compileDiagnostics"] = Diagnostics(compiled.diagnostics);
            if (compiled)
            {
                result["programs"] = compiled.plan->Programs().size();
                result["variables"] = compiled.plan->Variables().size();
                result["resources"] = compiled.plan->Resources().size();
                result["absentTextures"] = nlohmann::json::array();
                for (const auto& resource : compiled.plan->Resources())
                    if (resource.absentFile) result["absentTextures"].push_back(gimi::PathUtf8(resource.filename));
            }
        }
        std::cout << result.dump(2, ' ', true) << '\n';
        return result.at("compiled").get<bool>() ? 0 : loaded ? 3 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
