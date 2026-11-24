using System.IO;
using UnrealBuildTool;

public class GoldenFruitDialogue : ModuleRules
{
    public GoldenFruitDialogue(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "HTTP" });
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "InputCore", "Json", "Slate", "SlateCore", "UMG", "EnhancedInput", "HeadMountedDisplay", "XRBase"
        });

        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            PublicSystemLibraries.AddRange(new[] { "iphlpapi.lib", "ws2_32.lib" });

            const string Payload = "ThirdParty/LocalLLM";
            const string Server = Payload + "/server";
            const string Models = Payload + "/models";
            string[] ServerFiles =
            {
                "llama-server.exe", "llama-server-impl.dll", "llama-common.dll", "llama.dll", "mtmd.dll",
                "ggml.dll", "ggml-base.dll", "ggml-rpc.dll", "ggml-cpu-x64.dll", "libomp.dll",
                "LICENSE-LLVM-OpenMP", "LICENSE-llama.cpp.txt"
            };
            foreach (string FileName in ServerFiles)
            {
                StageLocalModelFile(Server + "/" + FileName);
            }
            foreach (string CpuLibrary in Directory.EnumerateFiles(Path.Combine(PluginDirectory, Server), "ggml-cpu-*.dll"))
            {
                string FileName = Path.GetFileName(CpuLibrary);
                if (FileName != "ggml-cpu-x64.dll")
                {
                    StageLocalModelFile(Server + "/" + FileName);
                }
            }
            StageLocalModelFile(Models + "/gemma-3-4b-it-Q4_K_M.gguf");
            StageLocalModelFile(Models + "/Notice.txt");
            StageLocalModelFile(Models + "/Gemma-Terms-of-Use.txt");

            // The child process needs its own app-local VC runtime beside llama-server.exe.
            const string Crt = "Binaries/ThirdParty/AppLocalDependencies/Win64/x64/Microsoft.VC.CRT";
            foreach (string FileName in new[] { "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll" })
            {
                RuntimeDependencies.Add("$(PluginDir)/" + Server + "/" + FileName,
                    Path.Combine(EngineDirectory, Crt, FileName), StagedFileType.NonUFS);
            }
        }
    }

    private void StageLocalModelFile(string RelativePath)
    {
        string SourcePath = Path.Combine(PluginDirectory, RelativePath);
        if (!File.Exists(SourcePath))
        {
            throw new BuildException("Missing Golden Fruit local model file: {0}", SourcePath);
        }
        RuntimeDependencies.Add("$(PluginDir)/" + RelativePath, StagedFileType.NonUFS);
    }
}
