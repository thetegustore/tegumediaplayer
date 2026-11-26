#include "plugins/shared_ring.hpp"

namespace tegu {

namespace {

// Each ring starts with this, so the side that opens it can check it has the size it expects
struct ring_header {
	uint32_t slot_count;
	uint32_t slot_size;
};

// Slots start on this boundary, which suits any data a slot holds
constexpr size_t header_space = 64;

}

std::unique_ptr<shared_ring> shared_ring::create(const std::wstring& name, uint32_t slot_count, uint32_t slot_size) {
	uint64_t size = header_space + uint64_t(slot_count) * slot_size;
	if (slot_count == 0 || slot_size == 0)
		return nullptr;

	std::unique_ptr<shared_ring> ring(new shared_ring);
	ring->m_slot_count = slot_count;
	ring->m_slot_size = slot_size;
	ring->m_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, DWORD(size >> 32), DWORD(size), (name + L".memory").c_str());
	if (!ring->m_mapping || GetLastError() == ERROR_ALREADY_EXISTS)
		return nullptr;
	ring->m_memory = static_cast<uint8_t*>(MapViewOfFile(ring->m_mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
	ring->m_free = CreateSemaphoreW(nullptr, LONG(slot_count), LONG(slot_count), (name + L".free").c_str());
	ring->m_filled = CreateSemaphoreW(nullptr, 0, LONG(slot_count), (name + L".filled").c_str());
	if (!ring->m_memory || !ring->m_free || !ring->m_filled)
		return nullptr;
	*reinterpret_cast<ring_header*>(ring->m_memory) = {slot_count, slot_size};
	return ring;
}

std::unique_ptr<shared_ring> shared_ring::open(const std::wstring& name, uint32_t slot_count, uint32_t slot_size) {
	std::unique_ptr<shared_ring> ring(new shared_ring);
	ring->m_slot_count = slot_count;
	ring->m_slot_size = slot_size;
	ring->m_mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, (name + L".memory").c_str());
	if (!ring->m_mapping)
		return nullptr;
	ring->m_memory = static_cast<uint8_t*>(MapViewOfFile(ring->m_mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
	ring->m_free = OpenSemaphoreW(SYNCHRONIZE | SEMAPHORE_MODIFY_STATE, FALSE, (name + L".free").c_str());
	ring->m_filled = OpenSemaphoreW(SYNCHRONIZE | SEMAPHORE_MODIFY_STATE, FALSE, (name + L".filled").c_str());
	if (!ring->m_memory || !ring->m_free || !ring->m_filled)
		return nullptr;

	// The mapping's own size rounds up to whole pages, so the header says what the ring holds
	MEMORY_BASIC_INFORMATION region = {};
	VirtualQuery(ring->m_memory, &region, sizeof(region));
	const auto& header = *reinterpret_cast<const ring_header*>(ring->m_memory);
	if (header.slot_count != slot_count || header.slot_size != slot_size || region.RegionSize < header_space + uint64_t(slot_count) * slot_size)
		return nullptr;
	return ring;
}

shared_ring::~shared_ring() {
	if (m_memory)
		UnmapViewOfFile(m_memory);
	for (HANDLE handle : {m_mapping, m_free, m_filled}) {
		if (handle)
			CloseHandle(handle);
	}
}

void* shared_ring::next_free() {
	return m_memory + header_space + size_t(m_write) * m_slot_size;
}

void shared_ring::publish() {
	m_write = (m_write + 1) % m_slot_count;
	ReleaseSemaphore(m_filled, 1, nullptr);
}

const void* shared_ring::next_filled() const {
	return m_memory + header_space + size_t(m_read) * m_slot_size;
}

void shared_ring::release() {
	m_read = (m_read + 1) % m_slot_count;
	ReleaseSemaphore(m_free, 1, nullptr);
}

}
