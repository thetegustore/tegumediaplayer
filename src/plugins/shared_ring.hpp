#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <windows.h>

namespace tegu {

// A ring of fixed-size slots in shared memory, which one process fills and another empties, in
// order. One semaphore counts the free slots and another the filled ones, so each side waits on its
// semaphore, together with any other handles it watches, and owns the next slot once the wait
// returns for that semaphore.
class shared_ring {
public:
	// Makes the ring's memory and semaphores under the name. Returns null when they can't be made.
	static std::unique_ptr<shared_ring> create(const std::wstring& name, uint32_t slot_count, uint32_t slot_size);

	// Opens a ring another process made. Returns null when it doesn't exist or has another size.
	static std::unique_ptr<shared_ring> open(const std::wstring& name, uint32_t slot_count, uint32_t slot_size);

	~shared_ring();

	shared_ring(const shared_ring&) = delete;
	shared_ring& operator=(const shared_ring&) = delete;

	uint32_t slot_count() const { return m_slot_count; }
	uint32_t slot_size() const { return m_slot_size; }

	// For the side that fills slots. After a wait on free_slots() returns for it, next_free() is the
	// slot to fill, and publish() hands it to the other side.
	HANDLE free_slots() const { return m_free; }
	void* next_free();
	void publish();

	// For the side that empties slots. After a wait on filled_slots() returns for it, next_filled() is
	// the slot to read, and release() gives it back.
	HANDLE filled_slots() const { return m_filled; }
	const void* next_filled() const;
	void release();

private:
	shared_ring() = default;

	HANDLE m_mapping = nullptr;
	uint8_t* m_memory = nullptr;
	HANDLE m_free = nullptr;
	HANDLE m_filled = nullptr;
	uint32_t m_slot_count = 0;
	uint32_t m_slot_size = 0;
	uint32_t m_write = 0; // the side that fills slots keeps its place, and the other side its own
	uint32_t m_read = 0;
};

}
