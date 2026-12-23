#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/internal/FatalError.h>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace l3d
{
	/* Keeps values at a fixed index until they are removed, after which the index is reused with another generation */
	template <typename Tag, typename T>
	class SlotMap
	{
	public:
		/* The kind of thing it holds, for error messages */
		explicit SlotMap(const char* kind) : kind(kind) {}

		Handle<Tag> Add(T value)
		{
			if (free_indices.empty())
			{
				free_indices.push_back(SlotCount());
				slots.emplace_back();
			}
			const u32 index = free_indices.back();
			free_indices.pop_back();

			slots[index].value = std::move(value);
			return { index, slots[index].generation };
		}

		void Remove(Handle<Tag> handle)
		{
			Get(handle);

			Slot& slot = slots[handle.index];
			slot.value.reset();
			slot.generation++;
			free_indices.push_back(handle.index);
		}

		bool Contains(Handle<Tag> handle) const
		{
			return handle.index < SlotCount() && slots[handle.index].value.has_value() && slots[handle.index].generation == handle.generation;
		}

		/* Stops the program if the handle was removed or never added */
		T& Get(Handle<Tag> handle)
		{
			if (!Contains(handle))
			{
				FatalError(std::string("The ") + kind + " is not in the scene, it was removed or belongs to another scene");
			}
			return *slots[handle.index].value;
		}

		/* What is at an index, or null if there is nothing */
		const T* Find(u32 index) const
		{
			return slots[index].value.has_value() ? &*slots[index].value : nullptr;
		}

		/* One more than the highest index that has been used */
		u32 SlotCount() const { return static_cast<u32>(slots.size()); }

	private:
		struct Slot
		{
			std::optional<T> value{};
			u32 generation{};
		};

		const char* kind{};
		std::vector<Slot> slots{};
		std::vector<u32> free_indices{};
	};
}
