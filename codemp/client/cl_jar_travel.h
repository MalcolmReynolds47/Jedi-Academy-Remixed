// SPDX-License-Identifier: GPL-2.0-only
#pragma once

void CL_JAR_TravelInit();
void CL_JAR_TravelFrame();
void CL_JAR_TravelReply(const char* message);
void CL_JAR_TravelCancel();
const char* CL_JAR_DisconnectCommand();
void CL_JAR_TravelConnect(const char* address);
bool CL_JAR_TravelCommand(const char* command);
bool CL_JAR_TravelRestricted();
bool CL_JAR_TravelGameState();
