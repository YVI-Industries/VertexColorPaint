using UnrealBuildTool;
public class VertexColorPaint : ModuleRules
{
    public VertexColorPaint(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new [] {"Core","CoreUObject","Engine"});
        PrivateDependencyModuleNames.AddRange(new [] {"RenderCore","RHI"});
        if (Target.bBuildEditor)
            PrivateDependencyModuleNames.AddRange(new [] {"UnrealEd","InputCore","Slate","SlateCore","EditorFramework","MeshDescription","StaticMeshDescription","PropertyEditor","MeshPaintingToolset","InteractiveToolsFramework","ImageCore","Projects",
                "AssetRegistry","AssetTools","ContentBrowser","ToolMenus","MaterialEditor"});
    }
}
