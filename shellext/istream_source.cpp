#include "istream_source.h"

#include "common/strings.h"

#include <algorithm>

namespace dvexo::shellext {

IStreamSource::IStreamSource(Microsoft::WRL::ComPtr<IStream> stream) : stream_(std::move(stream)) {}

int64_t IStreamSource::read_at(uint64_t offset, void* buf, uint64_t n) {
    LARGE_INTEGER pos{};
    pos.QuadPart = static_cast<LONGLONG>(offset);
    if (FAILED(stream_->Seek(pos, STREAM_SEEK_SET, nullptr))) return -1;
    ULONG want = static_cast<ULONG>(std::min<uint64_t>(n, 4u << 20));
    ULONG got = 0;
    HRESULT hr = stream_->Read(buf, want, &got);
    if (FAILED(hr)) return -1;
    return got; // S_FALSE with got == 0 means EOF
}

int64_t IStreamSource::size() {
    STATSTG st{};
    if (FAILED(stream_->Stat(&st, STATFLAG_NONAME))) return -1;
    return static_cast<int64_t>(st.cbSize.QuadPart);
}

std::string IStreamSource::name_hint() {
    STATSTG st{};
    if (FAILED(stream_->Stat(&st, STATFLAG_DEFAULT))) return {};
    std::string name;
    if (st.pwcsName) {
        name = narrow(st.pwcsName);
        CoTaskMemFree(st.pwcsName);
    }
    return name;
}

} // namespace dvexo::shellext
