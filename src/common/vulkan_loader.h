#pragma once
// libmpv-2.dll imports vulkan-1.dll even though we render with D3D11. Most PCs get that file from
// the graphics driver, but not all (virtual machines, basic display drivers). When Windows has no
// copy, load the Khronos loader shipped in <app>\vulkan\ first; the import then resolves to it.
// Call before the first libmpv function (libmpv is delay-loaded).

namespace dvexo {

// True when a Vulkan loader is available (system copy preferred). Cheap after the first call.
bool ensure_vulkan_loader();

}  // namespace dvexo
