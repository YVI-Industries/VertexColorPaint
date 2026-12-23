#pragma once

#if WITH_EDITOR
namespace VCPBlend
{
    // Editor session only. No actor, level or project setting owns this switch.
    bool IsEnabled();
    void SetEnabled(bool bEnable);
    bool NeedsReselection();
    void PrepareThumbnailSlots();
    void Shutdown();
}
#endif
