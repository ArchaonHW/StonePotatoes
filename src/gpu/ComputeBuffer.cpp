#include "ComputeBuffer.h"
#include <cstring>
#include <limits>
#include <stdexcept>

namespace StonePotatoes {
namespace GPU {

ComputeBuffer::ComputeBuffer(size_t elementSize, size_t count,
                             BufferUsage usage) {
    Allocate(elementSize, count, usage);
}

void ComputeBuffer::Allocate(size_t elementSize, size_t count,
                             BufferUsage usage) {
    if (elementSize == 0 || count == 0) {
        throw std::invalid_argument("ComputeBuffer: zero size");
    }
    if (count > std::numeric_limits<size_t>::max() / elementSize) {
        throw std::length_error("ComputeBuffer: allocation size overflow");
    }
    std::vector<uint8_t> data(elementSize * count, uint8_t{0});
    m_Data.swap(data);
    m_ElementSize = elementSize;
    m_Count = count;
    m_Usage = usage;
}

void ComputeBuffer::Release() {
    m_Data.clear();
    m_Data.shrink_to_fit();
    m_Count = 0;
    m_ElementSize = 0;
    m_Usage = BufferUsage::None;
}

void ComputeBuffer::Upload(const void* src, size_t bytes,
                           size_t dstOffset) {
    if (dstOffset > m_Data.size() || bytes > m_Data.size() - dstOffset) {
        throw std::out_of_range("ComputeBuffer::Upload overflow");
    }
    if (bytes == 0) return;
    if (!src) {
        throw std::invalid_argument("ComputeBuffer::Upload source is null");
    }
    std::memcpy(m_Data.data() + dstOffset, src, bytes);
}

void ComputeBuffer::Download(void* dst, size_t bytes,
                             size_t srcOffset) const {
    if (srcOffset > m_Data.size() || bytes > m_Data.size() - srcOffset) {
        throw std::out_of_range("ComputeBuffer::Download overflow");
    }
    if (bytes == 0) return;
    if (!dst) {
        throw std::invalid_argument("ComputeBuffer::Download destination is null");
    }
    std::memcpy(dst, m_Data.data() + srcOffset, bytes);
}

} // namespace GPU
} // namespace StonePotatoes
