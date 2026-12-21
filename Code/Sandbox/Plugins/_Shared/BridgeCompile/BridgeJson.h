// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Shared Compile: Small JSON reader for the Bridge Export Tool request header.
// The Resource Compiler links no Qt, so the code shared between the Sandbox plugin and the RC converter reads the
// package header with this instead of QJsonDocument. It covers what the DCC tools write (UTF-8, no comments).
#pragma once

#include <CryString/CryString.h>
#include <map>
#include <memory>
#include <vector>

namespace BridgeJson
{
struct SValue
{
	enum EType { Null, Bool, Number, String, Array, Object };
	EType                         type = Null;
	bool                          boolean = false;
	double                        number = 0.0;
	string                        text;
	std::vector<SValue>           items;
	std::map<string, SValue>      members;

	bool          IsNull() const   { return type == Null; }
	const SValue& operator[](const char* szKey) const
	{
		static const SValue s_null;
		auto it = members.find(szKey);
		return it == members.end() ? s_null : it->second;
	}
	const SValue& operator[](size_t index) const
	{
		static const SValue s_null;
		return index < items.size() ? items[index] : s_null;
	}
	bool   Has(const char* szKey) const                    { return members.find(szKey) != members.end(); }
	double AsNumber(double fallback = 0.0) const           { return type == Number ? number : type == Bool ? (boolean ? 1.0 : 0.0) : fallback; }
	// Clamped: a huge or non-finite number never reaches an undefined double-to-int conversion.
	int    AsInt(int fallback = 0) const                   { return type == Number && number == number ? int(number < -2147483647.0 ? -2147483647.0 : number > 2147483647.0 ? 2147483647.0 : number) : fallback; }
	bool   AsBool(bool fallback = false) const             { return type == Bool ? boolean : type == Number ? number != 0.0 : fallback; }
	string AsString(const char* szFallback = "") const     { return type == String ? text : string(szFallback); }
};

namespace Detail
{
struct SParser
{
	const char* p;
	const char* end;
	string      error;

	void Skip()
	{
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
			++p;
	}
	bool Fail(const char* szWhat)
	{
		if (error.empty())
			error = szWhat;
		return false;
	}
	static void AppendUtf8(string& out, unsigned code)
	{
		if (code < 0x80)
			out += char(code);
		else if (code < 0x800)
		{
			out += char(0xC0 | (code >> 6));
			out += char(0x80 | (code & 0x3F));
		}
		else if (code < 0x10000)
		{
			out += char(0xE0 | (code >> 12));
			out += char(0x80 | ((code >> 6) & 0x3F));
			out += char(0x80 | (code & 0x3F));
		}
		else
		{
			out += char(0xF0 | (code >> 18));
			out += char(0x80 | ((code >> 12) & 0x3F));
			out += char(0x80 | ((code >> 6) & 0x3F));
			out += char(0x80 | (code & 0x3F));
		}
	}
	bool Hex4(unsigned& code)
	{
		if (end - p < 4)
			return Fail("Short \\u escape.");
		code = 0;
		for (int i = 0; i < 4; ++i, ++p)
		{
			const char c = *p;
			code <<= 4;
			if (c >= '0' && c <= '9') code |= unsigned(c - '0');
			else if (c >= 'a' && c <= 'f') code |= unsigned(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') code |= unsigned(c - 'A' + 10);
			else return Fail("Bad \\u escape.");
		}
		return true;
	}
	bool ParseString(string& out)
	{
		++p; // opening quote
		while (p < end && *p != '"')
		{
			if (*p != '\\')
			{
				out += *p++;
				continue;
			}
			if (++p >= end)
				return Fail("Unterminated escape.");
			const char c = *p++;
			switch (c)
			{
			case '"': out += '"'; break;
			case '\\': out += '\\'; break;
			case '/': out += '/'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'n': out += '\n'; break;
			case 'r': out += '\r'; break;
			case 't': out += '\t'; break;
			case 'u':
				{
					unsigned code;
					if (!Hex4(code))
						return false;
					// Surrogate pair: Python's json.dumps escapes non-BMP characters this way. A surrogate without its
					// partner becomes U+FFFD, and the escape after an unpaired high surrogate is read on its own.
					if (code >= 0xD800 && code < 0xDC00)
					{
						unsigned low = 0;
						const char* const before = p;
						if (end - p >= 6 && p[0] == '\\' && p[1] == 'u')
						{
							p += 2;
							if (!Hex4(low))
								return false;
						}
						if (low >= 0xDC00 && low < 0xE000)
						{
							code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
						}
						else
						{
							code = 0xFFFD;
							p = before;
						}
					}
					else if (code >= 0xDC00 && code < 0xE000)
					{
						code = 0xFFFD;
					}
					AppendUtf8(out, code);
					break;
				}
			default:
				return Fail("Unknown escape.");
			}
		}
		if (p >= end)
			return Fail("Unterminated string.");
		++p; // closing quote
		return true;
	}
	bool ParseValue(SValue& value, int depth)
	{
		if (depth > 64)
			return Fail("JSON nested too deeply.");
		Skip();
		if (p >= end)
			return Fail("Unexpected end of JSON.");
		const char c = *p;
		if (c == '{')
		{
			value.type = SValue::Object;
			++p;
			Skip();
			if (p < end && *p == '}')
			{
				++p;
				return true;
			}
			for (;;)
			{
				Skip();
				if (p >= end || *p != '"')
					return Fail("Expected a key.");
				string key;
				if (!ParseString(key))
					return false;
				Skip();
				if (p >= end || *p != ':')
					return Fail("Expected ':'.");
				++p;
				// A repeated key replaces the earlier value (last one wins, as in QJsonDocument).
				SValue& member = value.members[key];
				member = SValue();
				if (!ParseValue(member, depth + 1))
					return false;
				Skip();
				if (p < end && *p == ',')
				{
					++p;
					continue;
				}
				if (p < end && *p == '}')
				{
					++p;
					return true;
				}
				return Fail("Expected ',' or '}'.");
			}
		}
		if (c == '[')
		{
			value.type = SValue::Array;
			++p;
			Skip();
			if (p < end && *p == ']')
			{
				++p;
				return true;
			}
			for (;;)
			{
				value.items.emplace_back();
				if (!ParseValue(value.items.back(), depth + 1))
					return false;
				Skip();
				if (p < end && *p == ',')
				{
					++p;
					continue;
				}
				if (p < end && *p == ']')
				{
					++p;
					return true;
				}
				return Fail("Expected ',' or ']'.");
			}
		}
		if (c == '"')
		{
			value.type = SValue::String;
			return ParseString(value.text);
		}
		if (end - p >= 4 && !strncmp(p, "true", 4))
		{
			value.type = SValue::Bool;
			value.boolean = true;
			p += 4;
			return true;
		}
		if (end - p >= 5 && !strncmp(p, "false", 5))
		{
			value.type = SValue::Bool;
			p += 5;
			return true;
		}
		if (end - p >= 4 && !strncmp(p, "null", 4))
		{
			p += 4;
			return true;
		}
		// Python writes NaN/Infinity for non-finite floats; read them rather than failing the whole export.
		if (end - p >= 3 && !strncmp(p, "NaN", 3))
		{
			value.type = SValue::Number;
			p += 3;
			return true;
		}
		char* numberEnd = nullptr;
		value.number = strtod(p, &numberEnd);
		if (numberEnd == p || numberEnd > end)
			return Fail("Bad JSON value.");
		value.type = SValue::Number;
		p = numberEnd;
		return true;
	}
};
} // namespace Detail

//! Parses UTF-8 JSON text. On failure returns false and sets error.
inline bool Parse(const char* pText, size_t length, SValue& out, string& error)
{
	// strtod needs a terminated buffer; copy once so the input need not be terminated.
	string text(pText, length);
	Detail::SParser parser { text.c_str(), text.c_str() + text.size(), "" };
	out = SValue();
	if (!parser.ParseValue(out, 0))
	{
		error = parser.error;
		return false;
	}
	parser.Skip();
	if (parser.p != parser.end)
	{
		error = "Unexpected text after the JSON value.";
		return false;
	}
	return true;
}
} // namespace BridgeJson
// End of Code Modification - Bridge Export Tool Shared Compile
