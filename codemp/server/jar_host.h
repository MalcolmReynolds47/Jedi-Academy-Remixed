// SPDX-License-Identifier: GPL-2.0-only
#pragma once

// A standalone dedicated process can supervise one private server executable
// per world. These hooks are inert in normal dedicated and listen games.
bool JAR_HostBootstrap(int& argc, char** argv, int& exitCode);
void JAR_HostConfigure();
void JAR_HostInit();
void JAR_HostFrame();
bool JAR_HostAccepting();

int NET_JAR_BoundPort();
bool NET_JAR_ReleaseHostPort(int port);
