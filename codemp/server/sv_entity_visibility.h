// BSP clusters touched by one linked multiplayer entity. GPL-2.0-only.
#pragma once

#include <algorithm>
#include <vector>

class SVEntityVisibility {
public:
	void Clear() {
		count = 0;
		extra.clear();
	}

	void Release() {
		count = 0;
		std::vector<int>().swap(extra);
	}

	void AddCluster(int cluster) {
		if (cluster < 0 || std::find(local, local + count, cluster) != local + count)
			return;
		if (count < localCapacity)
			local[count++] = cluster;
		else if (extra.empty() || extra.back() != cluster)
			extra.push_back(cluster);
	}

	void Finish() {
		if (extra.size() > 1) {
			std::sort(extra.begin(), extra.end());
			extra.erase(std::unique(extra.begin(), extra.end()), extra.end());
		}
	}

	bool Visible(const unsigned char* pvs, int rowBytes) const {
		if (!pvs || rowBytes <= 0)
			return false;
		const auto visible = [pvs, rowBytes](int cluster) {
			const int index = cluster >> 3;
			return index < rowBytes && (pvs[index] & (1u << (cluster & 7)));
		};
		return std::any_of(local, local + count, visible) ||
		       std::any_of(extra.begin(), extra.end(), visible);
	}

private:
	static constexpr int localCapacity = 16;
	int count = 0;
	int local[localCapacity];
	std::vector<int> extra;
};
