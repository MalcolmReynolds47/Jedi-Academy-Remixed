// SPDX-License-Identifier: GPL-2.0-only
#pragma once

// A standalone dedicated process can supervise one private server executable
// per world. These hooks are inert in normal dedicated and listen games.
bool JAR_HostBootstrap(int& argc, char** argv, int& exitCode);
void JAR_HostConfigure();
void JAR_HostInit();
void JAR_HostFrame();
bool JAR_HostAccepting();
bool JAR_HostMapAllowed(const char* name);
bool JAR_HostPeerAllowed(const struct netadr_s* from, int qport);
bool JAR_HostExactPort();
bool JAR_HostSeatAvailable(const struct netadr_s* from, int qport);
bool JAR_HostAdvertise();
enum class JAR_CampaignEntry { Admit, Retry, Refuse };
JAR_CampaignEntry JAR_HostEnterCampaign(struct client_s* client);
void JAR_HostCampaignCheckpoint(const char* selection);
bool JAR_HostCommand(struct client_s* client);
void JAR_HostDepart(struct client_s* client);
bool JAR_HostRequest(const char* command);

int NET_JAR_BoundPort();
bool NET_JAR_ReleaseHostPort(int port);
