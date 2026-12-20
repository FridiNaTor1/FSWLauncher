// CDirectFile. See direct_file.h.
#include "utility/direct_file.h"

#include <cstdio>

#include "main/location.h"
#include "import/pc/files.h"

CDirectFile::CDirectFile(const char* path, bool open) {
    if (!open) return;
    const std::string name = CDirectFilePath(path ? path : "");
    m_file = std::make_unique<MMI::MMIFILE>(0x8000);
    const bool ok = fsw::pc::installed() && path ? m_file->OpenNative(fsw::pc::filePath(path))
                                                : m_file->Open(name.c_str(), "rb");
    if (!ok) {
        std::printf("Failed to open [%s]\n", name.c_str());
        m_file.reset();
    }
}

CDirectFile::~CDirectFile() { Close(); }

void CDirectFile::Close() {
    if (m_file) m_file->Close();
    m_file.reset();
}

long CDirectFile::GetSize() const { return m_file ? m_file->GetFileSize() : 0; }

// Reads in 0x1000-byte pieces (the original updates the loading bar between them, LoadingProgress::Update; that is
// the front end's business here); -1 when a piece comes back short.
long CDirectFile::Read(void* dst, uint32_t size) {
    if (!m_file) return 0;
    uint32_t done = 0;
    while (done != size) {
        const int want = int(size - done > 0x1000 ? 0x1000 : size - done);
        const int got = m_file->Read(static_cast<uint8_t*>(dst) + done, want);
        if (got < 1 || got != want) return -1;
        done += uint32_t(got);
    }
    return long(done);
}
