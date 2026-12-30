#include "Extras.h"
#include <cctype>
#include <string_view>

namespace l3d
{
	/* The string starts after its opening quote. Null if it does not end. */
	static const char* FindClosingQuote(const char* string)
	{
		for (; *string != '\0' && *string != '"'; string++)
		{
			const bool is_escaped_character_next = *string == '\\' && string[1] != '\0';
			if (is_escaped_character_next)
			{
				string++;
			}
		}
		return *string == '"' ? string : nullptr;
	}

	static const char* SkipSpaces(const char* text)
	{
		while (std::isspace(static_cast<unsigned char>(*text)))
		{
			text++;
		}
		return text;
	}

	const char* FindProperty(const char* extras, const std::string& name)
	{
		int depth = 0;
		for (const char* text = extras; text != nullptr && *text != '\0'; text++)
		{
			if (*text == '{' || *text == '[')
			{
				depth++;
			}
			else if (*text == '}' || *text == ']')
			{
				depth--;
			}
			else if (*text == '"')
			{
				const char* const start = text + 1;
				text = FindClosingQuote(start);
				if (text == nullptr)
				{
					return nullptr;
				}

				const char* const after = SkipSpaces(text + 1);
				const bool is_name = depth == 1 && *after == ':';
				if (is_name && std::string_view(start, text) == name)
				{
					return SkipSpaces(after + 1);
				}
			}
		}
		return nullptr;
	}
}
