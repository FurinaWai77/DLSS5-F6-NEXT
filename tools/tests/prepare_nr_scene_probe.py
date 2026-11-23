"""Generate a test-only DX12 translation unit and MSBuild overlay outside a frozen F6 source tree."""

import argparse
from pathlib import Path
from xml.etree import ElementTree as ET


def generate(source, out):
    folder = source.resolve() / 'OptiScaler/shaders/dlssnr'
    probe = Path(__file__).resolve().parents[2] / 'OptiScaler/shaders/dlssnr/tests/SceneLightProbe.inl'
    out = out.resolve()
    out.mkdir(exist_ok=False, parents=True)
    text = (folder / 'DlssNr_Dx12.cpp').read_text(encoding='utf-8-sig')
    include = '#include "DlssNr_SceneCut.inl"'
    before = 'composed = DispatchPass(cmdList, resolveParams, resolveProxy, resolveAnswer, resolveOriginal, motionIn,'
    fresh = 'if (composed && historySceneDomain)'
    delivered = 'if (composed && CalibrationActive())'
    def copy(stage, resource, state):
        return f'SceneLightProbe::Copy(SceneLightProbe::{stage},cmdList,_device,{resource},{state},NrRecording(_device,cmdList))'
    begin = '''if (SceneLightProbe::armed)
            SceneLightProbe::BeforeResolve(*this,cmdList,_device,resolveParams,resolveProxy,resolveAnswer,resolveOriginal,
                motionIn,exposureTex,NrRecording(_device,cmdList),{
                    reuseFrame.frameNumber,reuseFrame.revision,modelInputSample.calls,completedModelPasses,effectivePasses,
                    reused,reuseFrame.modelReset || reusePlan.resetModel,historySceneDomain,cfg.DlssNrReconstruction.value_or_default(),
                    resolveParams.OriginalIsGameColour!=0,false,resolveParams.InputEncoding,
                    (resolveParams.UseGameExposure ? 1u : 0u) | (resolveParams.UseExposureWhitePoint ? 2u : 0u),
                    frame.PreExposure,resolveParams.WhitePoint,resolveParams.ExposureBaseScale,resolveParams.ExposurePreMul});
        '''
    export = 'extern "C" __declspec(dllexport) int F6SceneLightRead(unsigned arm,unsigned frame) { std::lock_guard lock(g_nrMutex); return SceneLightProbe::Read(arm,frame); }'
    for anchor, replacement in (
        (include, f'#include "{probe.as_posix()}"\n{include}'),
        (before, begin + before),
        (fresh, f"if (composed && SceneLightProbe::armed) {copy('Fresh', 'resolveTarget', 'D3D12_RESOURCE_STATE_UNORDERED_ACCESS')};\n        " + fresh),
        (delivered, 'if (composed && SceneLightProbe::armed) {\n'
         '            SceneLightProbe::context.historyRecorded = DetailHistory::Status().recorded;\n'
         f"            {copy('Delivered', 'target', 'targetState')};\n        }}\n        " + delivered),
        ('namespace DlssNr\n{\nbool UsesSourceOutput()', export + '\nnamespace DlssNr\n{\nbool UsesSourceOutput()'),
    ):
        if text.count(anchor) != 1:
            raise ValueError(f'expected one probe insertion point: {anchor}')
        text = text.replace(anchor, replacement)
    translation = out / 'SceneLightDiagnostic.cpp'
    translation.write_text(text, encoding='utf-8')
    project = ET.Element('Project', xmlns='http://schemas.microsoft.com/developer/msbuild/2003')
    group = ET.SubElement(project, 'ItemGroup')
    ET.SubElement(group, 'ClCompile', Remove=r'shaders\dlssnr\DlssNr_Dx12.cpp')
    unit = ET.SubElement(group, 'ClCompile', Include=str(translation))
    ET.SubElement(unit, 'AdditionalIncludeDirectories').text = str(folder) + ';%(AdditionalIncludeDirectories)'
    ET.ElementTree(project).write(out / 'probe.targets', encoding='utf-8', xml_declaration=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    generate(args.source, args.out)
