#include <menu/NrPresentFb16StatusText.h>

#include <array>
#include <string_view>

using DlssNr::PresentFb16::StatusText;
using DlssNr::ZzzFinishedResidual::Status;

constexpr bool CheckStatusText()
{
    struct Example { Status status; std::string_view english, chinese; };
    constexpr std::array examples {
        Example { Status::Off, "waiting to seed", "待播种" },
        Example { Status::CurrentOnly, "current-frame NR only", "仅使用当前帧 NR" },
        Example { Status::Seeded, "seed submitted", "已提交种子" },
        Example { Status::Reprojected, "history correction submitted; GPU completion unverified", "已提交历史修正；未验证 GPU 完成" },
        Example { Status::UnsupportedFormat, "unsupported color format", "不支持当前颜色格式" },
    };
    for (const auto& example : examples)
    {
        const std::string_view english = StatusText(example.status, true);
        const std::string_view chinese = StatusText(example.status, false);
        if (!english.starts_with("Present FB16:") || !chinese.starts_with("呈现 FB16：") ||
            english.find(example.english) == std::string_view::npos || chinese.find(example.chinese) == std::string_view::npos)
            return false;
        for (const auto& other : examples)
            if (example.status != other.status &&
                (english == StatusText(other.status, true) || chinese == StatusText(other.status, false)))
                return false;
    }
    return true;
}

static_assert(CheckStatusText());
using DlssNr::ZzzFinishedResidual::ObserveNativeEndpoint;
using DlssNr::ZzzFinishedResidual::PresentObservation;
using DlssNr::ZzzFinishedResidual::PresentReason;
static_assert(!ObserveNativeEndpoint(false, true, 10, 9));
static_assert(!ObserveNativeEndpoint(true, false, 10, 9));
static_assert(!ObserveNativeEndpoint(true, true, 10, 10));
static_assert(ObserveNativeEndpoint(true, true, 10, 9));
constexpr auto Recorded = PresentObservation{}.WithResult(PresentReason::HistorySubmitted, true);
constexpr auto Skipped = PresentObservation::Decode(Recorded.WithResult(PresentReason::Preparation, false).Encode());
static_assert(Skipped.reason == PresentReason::Preparation && Skipped.lastSubmission == Status::Reprojected &&
              !Skipped.packedCurrentModel);
static_assert(Skipped.WithResult(PresentReason::SeedOnly, false).lastSubmission == Status::Seeded);
static_assert(std::string_view(DlssNr::PresentFb16::PresentReasonText(PresentReason::Format, true)).find("unsupported") !=
              std::string_view::npos);
static_assert(std::string_view(StatusText(Status::Reprojected, true)).find("Pixel acceptance is unknown") != std::string_view::npos);
constexpr std::string_view DifferenceEnglish = DlssNr::PresentFb16::DifferenceText(true);
constexpr std::string_view DifferenceChinese = DlssNr::PresentFb16::DifferenceText(false);
static_assert(DifferenceEnglish.find("largest absolute SDR RGB channel difference") != std::string_view::npos &&
              DifferenceEnglish.find("1/gain") != std::string_view::npos &&
              DifferenceEnglish.find("not a rejection map, blend weight") != std::string_view::npos);
static_assert(DifferenceChinese.find("RGB 三通道的最大绝对差") != std::string_view::npos &&
              DifferenceChinese.find("1/增益") != std::string_view::npos &&
              DifferenceChinese.find("不是拒绝图、混合权重") != std::string_view::npos);
constexpr auto& PreviewChoices = DlssNr::PresentFb16::PreviewChoices;
static_assert(PreviewChoices[0] && PreviewChoices[1] && !PreviewChoices[2] && !PreviewChoices[3] &&
              !PreviewChoices[4] && PreviewChoices[5] && PreviewChoices[6] && !PreviewChoices[7]);

int main() {}
