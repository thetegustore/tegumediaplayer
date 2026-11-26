#pragma once

namespace dx9on11 {

// An object that MilkDrop's code shares between owners and frees as it does Direct3D 9 objects, with
// AddRef and Release. It starts with one owner and deletes itself when the last one releases it. All
// calls come from one thread.
class ref_counted {
public:
	ref_counted(const ref_counted&) = delete;
	ref_counted& operator=(const ref_counted&) = delete;

	unsigned long AddRef() {
		return ++m_owners;
	}

	unsigned long Release() {
		unsigned long owners = --m_owners;
		if (owners == 0)
			delete this;
		return owners;
	}

protected:
	ref_counted() = default;
	virtual ~ref_counted() = default;

private:
	unsigned long m_owners = 1;
};

}
