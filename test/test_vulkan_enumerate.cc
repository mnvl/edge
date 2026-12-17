// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

// Contract of vk_enumerate (vulkan_enumerate.h), Vulkan's two-call query made whole: the list is what the query holds when it answers; a list that
// grew between the count and the fill (VK_INCOMPLETE) is asked again, one that shrank is cut to what was written, and a query that fails or never
// settles is an error naming the operation, never a short or padded list.  The queries here are fakes, so no GPU is needed.

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "vulkan_enumerate.h"

namespace
{

/// A fake two-call query over `lists`: the n-th pair of calls sees lists[min(n, last)]; a count call moves to the next list after
/// `grow_after_count` of them, as a driver whose list changes between the two calls of a pair.
struct Fake
{
	std::vector<std::vector<int>> lists;
	int count_calls = 0, fill_calls = 0;
	bool grow_between = false;            // the list changes after each count call, before its fill
	VkResult count_result = VK_SUCCESS;

	std::vector<int> const &now(int n) const { return lists[size_t(std::min<int>(n, int(lists.size()) - 1))]; }

	VkResult operator()(uint32_t *count, int *data)
	{
		if (!data)
		{
			*count = uint32_t(now(count_calls).size());
			++count_calls;
			return count_result;
		}
		std::vector<int> const &l = now(grow_between ? count_calls : count_calls - 1);
		++fill_calls;
		uint32_t const n = std::min<uint32_t>(*count, uint32_t(l.size()));
		for (uint32_t i = 0; i < n; ++i)
			data[i] = l[i];
		*count = n;
		return n < l.size() ? VK_INCOMPLETE : VK_SUCCESS;
	}
};

std::string message_of(Fake &f)
{
	try
	{
		edge::vk_enumerate<int>(std::ref(f), "vkGetFakes");
	}
	catch (edge::vulkan_error const &e)
	{
		return e.what();
	}
	return "";
}

}

BOOST_AUTO_TEST_SUITE(vulkan_enumerate)

BOOST_AUTO_TEST_CASE(a_list_that_holds_still_is_read_in_one_pair_of_calls)
{
	Fake f{{{1, 2, 3}}};
	BOOST_TEST(edge::vk_enumerate<int>(std::ref(f), "vkGetFakes") == (std::vector<int>{1, 2, 3}), boost::test_tools::per_element());
	BOOST_TEST(f.count_calls == 1);
	BOOST_TEST(f.fill_calls == 1);
}

BOOST_AUTO_TEST_CASE(an_empty_list_is_empty_and_never_filled)
{
	Fake f{{{}}};
	BOOST_TEST(edge::vk_enumerate<int>(std::ref(f), "vkGetFakes").empty());
	BOOST_TEST(f.fill_calls == 0);
}

BOOST_AUTO_TEST_CASE(a_list_that_grew_between_the_count_and_the_fill_is_asked_again_and_comes_whole)
{
	// the first pair: the count says 2, the fill finds 4 (VK_INCOMPLETE); the second pair sees 4 both times
	Fake f{{{1, 2}, {1, 2, 3, 4}}};
	f.grow_between = true;
	BOOST_TEST(edge::vk_enumerate<int>(std::ref(f), "vkGetFakes") == (std::vector<int>{1, 2, 3, 4}), boost::test_tools::per_element());
	BOOST_TEST(f.count_calls == 2);
}

BOOST_AUTO_TEST_CASE(a_list_that_shrank_between_the_count_and_the_fill_is_cut_to_what_was_written)
{
	Fake f{{{1, 2, 3}, {7}}};
	f.grow_between = true;
	BOOST_TEST(edge::vk_enumerate<int>(std::ref(f), "vkGetFakes") == (std::vector<int>{7}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(a_list_that_never_settles_is_an_error_naming_the_operation_not_a_short_list)
{
	std::vector<std::vector<int>> growing;
	for (int n = 1; n < 40; ++n)
		growing.push_back(std::vector<int>(size_t(n), n));
	Fake f{growing};
	f.grow_between = true;
	std::string const m = message_of(f);
	BOOST_TEST(m.find("vkGetFakes") != std::string::npos, m);
	BOOST_TEST(m.find("VK_INCOMPLETE") != std::string::npos, m);
}

BOOST_AUTO_TEST_CASE(a_failing_count_is_an_error_naming_the_operation)
{
	Fake f{{{1}}};
	f.count_result = VK_ERROR_SURFACE_LOST_KHR;
	std::string const m = message_of(f);
	BOOST_TEST(m.find("vkGetFakes") != std::string::npos, m);
	BOOST_TEST(m.find("VK_ERROR_SURFACE_LOST_KHR") != std::string::npos, m);
}

BOOST_AUTO_TEST_SUITE_END()
