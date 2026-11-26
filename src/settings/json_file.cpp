#include "settings/json_file.hpp"

#include "util/file_bytes.hpp"

#include <fstream>
#include <iterator>
#include <limits>

namespace tegu {

using json = nlohmann::json;

json_file::json_file(std::filesystem::path path) : m_path(std::move(path)) {
}

const json& json_file::load() {
	m_document = json::object();
	std::ifstream in(m_path, std::ios::binary);
	if (in) {
		std::string text(std::istreambuf_iterator<char>(in), {});
		json parsed = json::parse(text, nullptr, false);
		if (parsed.is_object())
			m_document = std::move(parsed);
	}
	return m_document;
}

bool json_file::save(json document) {
	if (!write_file_bytes(m_path, document.dump(1, '\t', false, json::error_handler_t::replace) + '\n'))
		return false;
	m_document = std::move(document);
	return true;
}

json& object_at(json& parent, const char* key) {
	json& value = parent[key];
	if (!value.is_object())
		value = json::object();
	return value;
}

const json* find_object(const json& parent, const char* key) {
	auto it = parent.find(key);
	return it != parent.end() && it->is_object() ? &*it : nullptr;
}

void read_string(const json* parent, const char* key, std::string& out) {
	if (!parent)
		return;
	auto it = parent->find(key);
	if (it != parent->end() && it->is_string())
		out = it->get<std::string>();
}

void read_bool(const json* parent, const char* key, bool& out) {
	if (!parent)
		return;
	auto it = parent->find(key);
	if (it != parent->end() && it->is_boolean())
		out = it->get<bool>();
}

void read_strings(const json* parent, const char* key, std::vector<std::string>& out) {
	if (!parent)
		return;
	auto it = parent->find(key);
	if (it == parent->end() || !it->is_array())
		return;
	out.clear();
	for (const json& element : *it) {
		if (element.is_string())
			out.push_back(element.get<std::string>());
	}
}

void read_integer(const json* parent, const char* key, int& out) {
	if (!parent)
		return;
	auto it = parent->find(key);
	if (it == parent->end() || !it->is_number_integer())
		return;
	if (it->is_number_unsigned()) {
		auto value = it->get<json::number_unsigned_t>();
		if (value <= json::number_unsigned_t(std::numeric_limits<int>::max()))
			out = int(value);
		return;
	}
	auto value = it->get<json::number_integer_t>();
	if (value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max())
		out = int(value);
}

}
