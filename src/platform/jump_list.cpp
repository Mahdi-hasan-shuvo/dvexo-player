#include "platform/jump_list.h"

#include <shlobj.h>
#include <shobjidl.h>
#include <wil/com.h>

namespace dvexo::platform {

bool set_app_user_model_id() {
    return SUCCEEDED(SetCurrentProcessExplicitAppUserModelID(kAppUserModelId));
}

bool add_recent(const std::filesystem::path& file) {
    wil::com_ptr_nothrow<IShellItem> item;
    if (FAILED(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&item)))) return false;
    SHARDAPPIDINFO info{};
    info.psi = item.get();
    info.pszAppID = kAppUserModelId;
    SHAddToRecentDocs(SHARD_APPIDINFO, &info);
    return true;
}

bool rebuild_jump_list() {
    auto list = wil::CoCreateInstanceNoThrow<ICustomDestinationList>(CLSID_DestinationList);
    if (!list) return false;
    list->SetAppID(kAppUserModelId);
    UINT max_slots = 0;
    wil::com_ptr_nothrow<IObjectArray> removed;
    if (FAILED(list->BeginList(&max_slots, IID_PPV_ARGS(&removed)))) return false;
    if (FAILED(list->AppendKnownCategory(KDC_RECENT))) {
        list->AbortList();
        return false;
    }
    return SUCCEEDED(list->CommitList());
}

bool clear_recent() {
    auto dest = wil::CoCreateInstanceNoThrow<IApplicationDestinations>(CLSID_ApplicationDestinations);
    if (!dest) return false;
    dest->SetAppID(kAppUserModelId);
    return SUCCEEDED(dest->RemoveAllDestinations());
}

} // namespace dvexo::platform
