#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace tegu {

// A JSON object kept in a file. It holds the whole document as last read or written, so writing
// back keeps the keys the program doesn't know, such as those a newer version wrote.
class json_file {
public:
	explicit json_file(std::filesystem::path path);

	const std::filesystem::path& path() const { return m_path; }
	const nlohmann::json& document() const { return m_document; }

	// Reads the file. A missing or unreadable file, or one that doesn't hold an object, reads as an
	// empty object.
	const nlohmann::json& load();

	// Replaces the file with the document, creating its folder when needed. Returns false when it
	// can't be written or the path is empty, and then the file and document() keep what they held.
	bool save(nlohmann::json document);

private:
	std::filesystem::path m_path;
	nlohmann::json m_document = nlohmann::json::object();
};

// The object under the key, made anew when the key is missing or holds something else
nlohmann::json& object_at(nlohmann::json& parent, const char* key);

// The object under the key, or null when the key is missing or holds something else
const nlohmann::json* find_object(const nlohmann::json& parent, const char* key);

// Reads the value under the key in the object. Leaves out unchanged when the object is null, or
// the key is missing or holds another type.
void read_string(const nlohmann::json* parent, const char* key, std::string& out);

// Reads the true or false under the key in the same way
void read_bool(const nlohmann::json* parent, const char* key, bool& out);

// Reads the array of strings under the key in the same way. Elements that aren't strings are left
// out of the list.
void read_strings(const nlohmann::json* parent, const char* key, std::vector<std::string>& out);

// Reads the whole number under the key in the same way. A number outside the range of int leaves
// out unchanged too.
void read_integer(const nlohmann::json* parent, const char* key, int& out);

// How a file names a choice of an enumeration
template <class E>
struct enum_name {
	E value;
	const char* name;
};

// Reads the choice named under the key in the same way. A name the table doesn't know leaves out
// unchanged too.
template <class E, size_t N>
void read_enum(const nlohmann::json* parent, const char* key, const enum_name<E> (&names)[N], std::optional<E>& out) {
	std::string name;
	read_string(parent, key, name);
	for (const enum_name<E>& n : names) {
		if (name == n.name)
			out = n.value;
	}
}

template <class E, size_t N>
void read_enum(const nlohmann::json* parent, const char* key, const enum_name<E> (&names)[N], E& out) {
	std::optional<E> read;
	read_enum(parent, key, names, read);
	if (read)
		out = *read;
}

// The name of the choice, or the table's first name for a value it lacks
template <class E, size_t N>
const char* name_of(const enum_name<E> (&names)[N], E value) {
	for (const enum_name<E>& n : names) {
		if (n.value == value)
			return n.name;
	}
	return names[0].name;
}

}
