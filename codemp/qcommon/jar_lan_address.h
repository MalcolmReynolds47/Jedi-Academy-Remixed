// JA:R local session sharing. GPL-2.0-only
#pragma once

#include <string.h>

static inline int JAR_PrivateIPv4(const unsigned char *ip)
{
	return ip[0] == 10 || (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31)
		|| (ip[0] == 192 && ip[1] == 168);
}

// A specific bind can receive only on that address. For a wildcard bind,
// retain the original interface order and skip aliases with the same IP.
static inline int JAR_LanAddresses(const unsigned char *bound, const unsigned char local[][4],
	int size, int index, unsigned char selected[4])
{
	memset(selected, 0, 4);
	if (bound[0] || bound[1] || bound[2] || bound[3]) {
		if (!JAR_PrivateIPv4(bound))
			return 0;
		if (!index)
			memcpy(selected, bound, 4);
		return 1;
	}
	int count = 0;
	for (int i = 0; i < size; ++i) {
		if (!JAR_PrivateIPv4(local[i]))
			continue;
		int earlier = 0;
		while (earlier < i && memcmp(local[earlier], local[i], 4))
			++earlier;
		if (earlier != i)
			continue;
		if (index == count)
			memcpy(selected, local[i], 4);
		++count;
	}
	return count;
}
