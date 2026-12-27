// Read stock recordings of the graphical client using its real packet-entity parser.
#include <fstream>

static void DemoGameState(msg_t *msg) {
    // A gamestate starts a new set of baselines and delta history.
    memset(cl.entityBaselines, 0, sizeof(cl.entityBaselines));
    memset(cl.snapshots, 0, sizeof(cl.snapshots));
    cl.parseEntitiesNum = 0;
    MSG_ReadLong(msg);
    for (int op = MSG_ReadByte(msg); op != svc_EOF; op = MSG_ReadByte(msg)) {
        if (op == svc_configstring) {
            MSG_ReadShort(msg);
            MSG_ReadBigString(msg);
        } else if (op == svc_baseline) {
            int number = MSG_ReadBits(msg, GENTITYNUM_BITS);
            if (number < 0 || number >= ENTITYNUM_WORLD)
                throw std::runtime_error("Invalid demo baseline");
            entityState_t empty{};
            MSG_ReadDeltaEntity(msg, &empty, &cl.entityBaselines[number], number);
        } else {
            throw std::runtime_error("Unexpected demo gamestate command");
        }
    }
    MSG_ReadLong(msg); // Client slot.
    MSG_ReadLong(msg); // Pure checksum feed.
    if (MSG_ReadShort(msg) != 0)
        throw std::runtime_error("Unsupported demo terrain data");
}

#include "../../codemp/game/jar_mp_portalgun.h"
#include "../../codemp/game/jar_mp_gel.h"

enum class DemoView { PortalTravel, GelMotion, Crowd, Rider, Vehicle, Timing, Delivery, FieldCost, IdleNpc, Throw, PlayerGrip, PropGrip, Alert, ActorCombat, Respawn, Saber, SaberLock };

static void DemoCrowdFrame(msg_t *msg, int sequence, DemoView view) {
    clSnapshot_t frame{};
    frame.messageNum = sequence;
    frame.serverTime = MSG_ReadLong(msg);
    const int delta = MSG_ReadByte(msg);
    frame.snapFlags = MSG_ReadByte(msg);
    const int areaBytes = MSG_ReadByte(msg);
    if (areaBytes < 0 || static_cast<size_t>(areaBytes) > sizeof(frame.areamask))
        throw std::runtime_error("Invalid demo area mask");
    MSG_ReadData(msg, frame.areamask, areaBytes);
    clSnapshot_t *prior = delta ? &cl.snapshots[(sequence - delta) & PACKET_MASK] : nullptr;
    if (prior && (!prior->valid || prior->messageNum != sequence - delta ||
                  cl.parseEntitiesNum - prior->parseEntitiesNum > MAX_PARSE_ENTITIES - 128))
        throw std::runtime_error("Missing demo delta base");
    MSG_ReadDeltaPlayerstate(msg, prior ? &prior->ps : nullptr, &frame.ps);
    if (frame.ps.m_iVehicleNum)
        MSG_ReadDeltaPlayerstate(msg, prior ? &prior->vps : nullptr, &frame.vps, qtrue);
    const int entityStart = msg->bit;
    demoCost.active = view == DemoView::FieldCost && prior && !(frame.snapFlags & SNAPFLAG_NOT_ACTIVE);
    demoCost.compareIdle = view == DemoView::IdleNpc && prior && !(frame.snapFlags & SNAPFLAG_NOT_ACTIVE);
    demoCost.savedBits = 0;
    CL_ParsePacketEntities(msg, prior, &frame);
    if (demoCost.compareIdle) {
        int stopped = 0, nonzeroTimestamp = 0, moving = 0;
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
            if (e.eType != ET_NPC || e.pos.trType != TR_LINEAR_STOP)
                continue;
            if (VectorCompare(e.pos.trDelta, vec3_origin) && (e.event & ~EV_EVENT_BITS) != EV_GLASS_SHATTER) {
                ++stopped;
                if (e.pos.trTime)
                    ++nonzeroTimestamp;
            } else {
                ++moving;
            }
        }
        printf("%d %d %d %d %d %d\n", frame.serverTime, msg->cursize, demoCost.savedBits,
               stopped, nonzeroTimestamp, moving);
    }
    demoCost.compareIdle = false;
    if (demoCost.active) {
        ++demoCost.deltaFrames;
        demoCost.messageBits += msg->cursize * 8;
        demoCost.entityBits += msg->bit - entityStart;
    }
    demoCost.active = false;
    frame.valid = qtrue;
    cl.snapshots[sequence & PACKET_MASK] = frame;
    if (view == DemoView::FieldCost || view == DemoView::IdleNpc || (frame.snapFlags & SNAPFLAG_NOT_ACTIVE))
        return;
    if (view == DemoView::PortalTravel || view == DemoView::GelMotion) {
        const auto &p = frame.ps;
        auto printPose = [](char kind, int number, int tag, const vec3_t origin, const vec3_t velocity, const vec3_t angles) {
            printf(" %c,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g", kind, number, tag,
                   origin[0], origin[1], origin[2], velocity[0], velocity[1], velocity[2], angles[0], angles[1], angles[2]);
        };
        printf("%d", frame.serverTime);
        printPose('s', p.clientNum, p.eFlags & EF_TELEPORT_BIT, p.origin, p.velocity, p.viewangles);
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
            if (view == DemoView::GelMotion && JAR_MP_GelPatch(&e))
                printf(" g,%d,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g", e.number, e.bolt2, e.time,
                       e.pos.trBase[0], e.pos.trBase[1], e.pos.trBase[2], e.origin2[0], e.origin2[1], e.origin2[2]);
            else if (view == DemoView::PortalTravel && JAR_MP_PortalGunEndpoint(&e))
                printf(" g,%d,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g", e.bolt2, e.number, e.otherEntityNum,
                       e.pos.trBase[0], e.pos.trBase[1], e.pos.trBase[2], e.apos.trBase[0], e.apos.trBase[1], e.apos.trBase[2]);
            else if (e.eType == ET_PLAYER && e.number != p.clientNum)
                printPose('r', e.number, e.eFlags & EF_TELEPORT_BIT, e.pos.trBase, e.pos.trDelta, e.apos.trBase);
        }
        puts("");
        return;
    }
    if (view == DemoView::Respawn) {
        const auto &p = frame.ps;
        const unsigned inventory = p.stats[STAT_WEAPONS];
        printf("%d %d %d %d %d %d %u %d %d %d %d %d %d", frame.serverTime, p.clientNum,
               p.persistant[PERS_SPAWN_COUNT], p.stats[STAT_HEALTH], p.stats[STAT_MAX_HEALTH],
               p.pm_type == PM_DEAD, inventory, !!(inventory & (1u << WP_PHYSGUN)),
               !!(inventory & (1u << WP_TOOLGUN)), !!(inventory & (1u << WP_ROCKET_LAUNCHER)),
               !!(inventory & (1u << WP_PRISM_CARBINE)), p.weapon, p.stats[STAT_JAR_PHYSGUN_HOLD] - 1);
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
            if (e.eType == ET_GENERAL && e.generic1 == 250)
                printf(" %d", e.number);
        }
        puts("");
        return;
    }
    if (view == DemoView::SaberLock) {
        const auto &p = frame.ps;
        printf("%d %d %d %d %d %d %.9g %.9g %.9g %.9g %.9g %.9g", frame.serverTime,
               p.commandTime, p.clientNum, p.saberLockEnemy, p.saberLockFrame, p.saberLockTime,
               p.origin[0], p.origin[1], p.origin[2], p.velocity[0], p.velocity[1], p.velocity[2]);
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
            if ((e.eType == ET_PLAYER && e.number != p.clientNum) || e.eType == ET_NPC)
                printf(" %d,%d", e.number, e.forceFrame);
        }
        puts("");
        return;
    }
    if (view == DemoView::Saber) {
        // Pair the local player state with what observers actually received.
        // Command time and countdowns exist only on the fighter's connection.
        const auto &p = frame.ps;
        printf("%d %d %d %d %d %d %d %d %d %d %d %d %d %.9g %.9g %.9g",
               frame.serverTime, p.commandTime, p.clientNum, p.stats[STAT_HEALTH],
               !!(p.eFlags & EF_FIRING), p.weapon, p.saberHolstered, p.saberMove,
               p.saberBlocked, p.weaponTime, p.torsoAnim, p.torsoFlip, p.torsoTimer,
               p.origin[0], p.origin[1], p.origin[2]);
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
            if ((e.eType == ET_PLAYER && e.number != p.clientNum) || e.eType == ET_NPC)
                printf(" %d,%d,%d,%d,%d,%d,%.9g,%.9g,%.9g", e.number, e.weapon, e.saberHolstered,
                       e.saberMove, e.torsoAnim, e.torsoFlip, e.pos.trBase[0], e.pos.trBase[1], e.pos.trBase[2]);
        }
        puts("");
        return;
    }
    if (view == DemoView::ActorCombat) {
        printf("%d %d %d", frame.serverTime, frame.ps.stats[STAT_HEALTH], frame.ps.stats[STAT_ARMOR]);
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
            if (e.eType == ET_NPC)
                printf(" n,%d,%d,%d,%d", e.number, e.NPC_class, e.legsAnim, e.torsoAnim);
            if (e.eType == ET_NPC && e.NPC_class == CLASS_MARK2) {
                if (e.legsAnim == BOTH_RUN1START) printf(" p,rise");
                if (e.legsAnim == BOTH_RUN1STOP) printf(" p,deploy");
            }
            if (e.eType == ET_NPC && e.NPC_class == CLASS_GALAKMECH)
                printf(" g,%u,%u,%d,%d", (unsigned)e.surfacesOn, (unsigned)e.surfacesOff, e.loopSound, frame.messageNum);
            if (e.eType == ET_MISSILE)
                printf(" m,%d,%d,%d", e.number, e.weapon, e.pos.trTime);
        }
        puts("");
        return;
    }
    if (view == DemoView::Alert) {
        const auto &p = frame.ps;
        printf("%d %d %d %d %d %d %.9g %.9g", frame.serverTime, p.clientNum, p.stats[STAT_HEALTH],
               p.stats[STAT_ARMOR], (p.eFlags & EF_FIRING) != 0, p.weapon == WP_BLASTER, p.origin[0], p.origin[1]);
        for (int j = 0; j < frame.numEntities; ++j) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + j) & (MAX_PARSE_ENTITIES - 1)];
            if (e.eType == ET_NPC)
                printf(" %d,%d,%.9g,%.9g,%.9g", e.number, (e.eFlags & EF_FIRING) != 0,
                       e.apos.trBase[YAW], e.pos.trBase[0], e.pos.trBase[1]);
        }
        puts("");
        return;
    }
    if (view == DemoView::Delivery) {
        printf("%d %d %d %d\n", frame.serverTime, sequence, delta ? sequence - delta : -1, msg->cursize);
        return;
    }
    if (view == DemoView::Timing) {
        printf("%d %d\n", frame.serverTime, (frame.snapFlags & SNAPFLAG_RATE_DELAYED) != 0);
        return;
    }
    if (view == DemoView::PropGrip) {
        const auto &p = frame.ps;
        printf("%d %d %d %.9g,%.9g,%.9g %.9g,%.9g,%.9g", frame.serverTime, p.clientNum,
               p.stats[STAT_JAR_PHYSGUN_HOLD] - 1, p.origin[0], p.origin[1], p.origin[2] + p.viewheight,
               p.viewangles[PITCH], p.viewangles[YAW], p.viewangles[ROLL]);
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
            if (e.eType != ET_GENERAL)
                continue;
            if (e.generic1 == 250)
                printf(" p,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g", e.number,
                       e.pos.trBase[0], e.pos.trBase[1], e.pos.trBase[2],
                       e.apos.trBase[PITCH], e.apos.trBase[YAW], e.apos.trBase[ROLL]);
            if (e.generic1 == 252)
                printf(" b,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g", e.otherEntityNum, e.otherEntityNum2,
                       e.origin2[0], e.origin2[1], e.origin2[2], e.angles2[0], e.angles2[1], e.angles2[2]);
            if (e.generic1 == 253)
                printf(" t,%d,%.9g,%.9g,%.9g", e.otherEntityNum, e.origin2[0], e.origin2[1], e.origin2[2]);
        }
        puts("");
        return;
    }
    if (view == DemoView::PlayerGrip) {
        const auto &p = frame.ps;
        printf("%d %d %d %d %d %d,%d,%.9g,%.9g,%.9g", frame.serverTime, p.clientNum,
               p.stats[STAT_JAR_PHYSGUN_HOLD]-1, p.stats[STAT_HEALTH], p.pm_type == PM_FREEZE,
               p.clientNum, p.legsAnim == BOTH_CHOKE3 && p.torsoAnim == BOTH_CHOKE3,
               p.origin[0], p.origin[1], p.origin[2]);
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum+i) & (MAX_PARSE_ENTITIES-1)];
            if (e.eType == ET_PLAYER && e.number != p.clientNum)
                printf(" %d,%d,%.9g,%.9g,%.9g", e.number, e.legsAnim == BOTH_CHOKE3 && e.torsoAnim == BOTH_CHOKE3,
                       e.pos.trBase[0], e.pos.trBase[1], e.pos.trBase[2]);
        }
        puts("");
        return;
    }
    if (view == DemoView::Throw) {
        printf("%d %d %d", frame.serverTime, frame.ps.clientNum, frame.ps.stats[STAT_JAR_PHYSGUN_HOLD] - 1);
        for (int i = 0; i < frame.numEntities; ++i) {
            const auto &e = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
            if (e.eType == ET_NPC)
                printf(" %d,%d,%d,%d,%.9g,%.9g,%.9g", e.number, e.groundEntityNum != ENTITYNUM_NONE,
                       e.legsAnim == BOTH_CHOKE3 && e.torsoAnim == BOTH_CHOKE3,
                       e.eFlags, e.pos.trBase[0], e.pos.trBase[1], e.pos.trBase[2]);
        }
        puts("");
        return;
    }
    printf("%d %d %d", frame.serverTime, frame.ps.clientNum, frame.ps.stats[STAT_HEALTH]);
    const bool vehicle = view == DemoView::Vehicle;
    if (view != DemoView::Crowd)
        printf(" s,%d,%d,%.9g,%.9g,%.9g", frame.ps.clientNum,
               vehicle ? frame.ps.m_iVehicleNum : frame.ps.groundEntityNum,
               frame.ps.origin[0], frame.ps.origin[1], frame.ps.origin[2]);
    if (vehicle && frame.ps.m_iVehicleNum)
        printf(" v,%d,%d,%.9g,%.9g,%.9g", frame.ps.m_iVehicleNum, frame.vps.m_iVehicleNum,
               frame.vps.origin[0], frame.vps.origin[1], frame.vps.origin[2]);
    for (int i = 0; i < frame.numEntities; ++i) {
        const auto &entity = cl.parseEntities[(frame.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
        if (vehicle && entity.number == frame.ps.m_iVehicleNum && frame.ps.m_iVehicleNum)
            continue; // The driver receives the full vehicle playerstate above.
        if (view != DemoView::Crowd && entity.eType == ET_PLAYER && entity.number != frame.ps.clientNum)
            printf(" r,%d,%d,%.9g,%.9g,%.9g", entity.number,
                   vehicle ? entity.m_iVehicleNum : entity.groundEntityNum,
                   entity.pos.trBase[0], entity.pos.trBase[1], entity.pos.trBase[2]);
        else if (vehicle && entity.eType == ET_NPC && entity.NPC_class == CLASS_VEHICLE)
            printf(" v,%d,%d,%.9g,%.9g,%.9g", entity.number, entity.m_iVehicleNum,
                   entity.pos.trBase[0], entity.pos.trBase[1], entity.pos.trBase[2]);
        else if (entity.eType == ET_NPC || (entity.eType == ET_GENERAL && entity.generic1 == 250))
            printf(" %c,%d,%d,%.9g,%.9g,%.9g", entity.eType == ET_NPC ? 'n' : 'p', entity.number,
                   entity.eFlags, entity.pos.trBase[0], entity.pos.trBase[1], entity.pos.trBase[2]);
    }
    puts("");
}

static int ReadCrowdDemo(const char *path, DemoView view = DemoView::Crowd) {
    std::ifstream stream(path, std::ios::binary);
    std::vector<byte> bytes(MAX_MSGLEN);
    try {
        for (;;) {
            int32_t header[2];
            if (!stream.read(reinterpret_cast<char *>(header), sizeof(header)))
                throw std::runtime_error("Missing demo end marker");
            const int sequence = LittleLong(header[0]), size = LittleLong(header[1]);
            if (size == -1 && sequence == -1) {
                if (view == DemoView::FieldCost)
                    PrintDemoCosts();
                return 0;
            }
            if (sequence < 0 || size < 0 || size > MAX_MSGLEN ||
                !stream.read(reinterpret_cast<char *>(bytes.data()), size))
                throw std::runtime_error("Incomplete demo packet");
            msg_t msg;
            MSG_Init(&msg, bytes.data(), MAX_MSGLEN);
            msg.cursize = size;
            MSG_BeginReading(&msg);
            MSG_ReadLong(&msg);
            for (int op = MSG_ReadByte(&msg); op != svc_EOF; op = MSG_ReadByte(&msg)) {
                switch (op) {
                case svc_nop: case svc_mapchange: break;
                case svc_serverCommand: MSG_ReadLong(&msg); MSG_ReadString(&msg); break;
                case svc_setgame: MSG_ReadString(&msg); break;
                case svc_gamestate: DemoGameState(&msg); break;
                case svc_snapshot: DemoCrowdFrame(&msg, sequence, view); break;
                default: throw std::runtime_error("Unexpected demo command");
                }
            }
            if (msg.readcount > msg.cursize)
                throw std::runtime_error("Truncated demo payload");
        }
    } catch (const std::exception &error) {
        fprintf(stderr, "%s: %s\n", path, error.what());
        return 1;
    }
}
