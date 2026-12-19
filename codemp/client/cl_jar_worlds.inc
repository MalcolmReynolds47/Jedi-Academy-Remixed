// Local presentation state only. The worker is authoritative for roster,
// ownership, permissions and admission. A notification never starts travel.
struct DirectoryEntry {
    int members, received;
    char groups[(Players + 3)/4][4*Names+1];
};
DirectoryEntry directory[Slots];
int remainingRows;

void DirectoryReset() {
    Cvar_Set("ui_jarWorldOffer","");
    Cvar_Set("ui_jarWorldAdmin","0");
    Cvar_Set("ui_jarWorldSaving","0");
    Cvar_Set("ui_jarWorldError","");
    remainingRows = 0;
    for (int slot = 1; slot <= Slots; ++slot) {
        directory[slot-1] = {};
        Cvar_Set(va("ui_jarWorldRow%d",slot),"");
    }
}

bool WorldMessage(const char* command) {
    if (std::strncmp(command,"jar_world_",10)) return false;
    const char *info = Info();
    if (clc.demoplaying || !Session(Info_ValueForKey(info,"jar_worldSession"))) return true;
    const int here = Number(Info_ValueForKey(info,"jar_worldId"),Slots);
    const int port = Number(Info_ValueForKey(info,"jar_worldBasePort"),65535);
    if (!here || !port) return true;
    if (!std::strcmp(command,"jar_world_error")) {
        if (Cmd_Argc()==2) {
            char message[150];
            Q_strncpyz(message,Cmd_Argv(1),sizeof(message));
            Q_CleanStr(message);
            Cvar_Set("ui_jarWorldError",message);
            Com_Printf("JA:R worlds: %s\n",message);
        }
        return true;
    }
    const int slot = Number(Cmd_Argv(1),Slots);
    if (!slot) return true;
    DirectoryEntry& entry = directory[slot-1];
    if (!std::strcmp(command,"jar_world_list") && Cmd_Argc()==4 && slot==here) {
        int rows = Number(Cmd_Argv(3),Slots);
        if (!rows) return true;
        remainingRows = rows;
        const bool admin = !std::strcmp(Cmd_Argv(2),"1");
        Cvar_Set("ui_jarWorldAdmin",admin ? "1":"0");
        if (!admin) Cvar_Set("ui_jarWorldSaving","0");
        for (int i=1;i<=Slots;++i) {
            directory[i-1]={};
            Cvar_Set(va("ui_jarWorldRow%d",i),"");
        }
    } else if (!std::strcmp(command,"jar_world_saving") && Cmd_Argc()==3 && slot==here) {
        Cvar_Set("ui_jarWorldSaving",!std::strcmp(Cmd_Argv(2),"1") ? "1":"0");
    } else if (!std::strcmp(command,"jar_world_player") && Cmd_Argc()==3 && entry.received<entry.members) {
        char name[Names];
        Q_strncpyz(name,Cmd_Argv(2),sizeof(name));
        Q_CleanStr(name);
        for (char *c=name;*c;++c) if (*c=='|' || *c=='"' || *c=='\\' || *c==';') *c='_';
        int batch = entry.received++ / 4;
        char *group=entry.groups[batch];
        if (*group) Q_strcat(group,sizeof(entry.groups[batch]),"|");
        Q_strcat(group,sizeof(entry.groups[batch]),*name?name:"Player");
        Cvar_Set(va("ui_jarWorldNames%d_%d",slot,batch),group);
    } else if (Cmd_Argc()>=4 && jar::mapPicker::SafeName(Cmd_Argv(2)) &&
               CanTravel(port,slot,Number(Cmd_Argv(3),65535))) {
        if (!std::strcmp(command,"jar_world_offer") && Cmd_Argc()==4 && slot!=here) {
            Cvar_Set("ui_jarWorldOffer",va("%d %s",slot,Cmd_Argv(2)));
            Com_Printf("World %d is ready. Open the game menu to join %s or stay here.\n",slot,Cmd_Argv(2));
        } else if (!std::strcmp(command,"jar_world_info") && Cmd_Argc()==7 && remainingRows>0) {
            const char *phase=Cmd_Argv(4);
            if (std::strcmp(phase,"ready") && std::strcmp(phase,"loading") &&
                std::strcmp(phase,"sleeping") && std::strcmp(phase,"failed") && std::strcmp(phase,"stopping"))
                return true;
            int population=Number(Cmd_Argv(5),Players), capacity=Number(Cmd_Argv(6),Players);
            if (!capacity || population>capacity || (!population && std::strcmp(Cmd_Argv(5),"0"))) return true;
            --remainingRows;
            entry.members=population;
            char text[128];
            Com_sprintf(text,sizeof(text),"%s %s %s %d %d",Cmd_Argv(2),Cmd_Argv(3),phase,population,capacity);
            Cvar_Set(va("ui_jarWorldRow%d",slot),text);
            for (int i=0;i<(population+3)/4;++i)
                Cvar_Set(va("ui_jarWorldNames%d_%d",slot,i),"");
        }
    }
    return true;
}
