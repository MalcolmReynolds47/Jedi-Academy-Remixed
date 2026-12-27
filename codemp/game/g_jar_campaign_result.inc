// SPDX-License-Identifier: GPL-2.0-only
// Mission selection and credits both commit a worldless party snapshot.
// These retries use server time even when no party member remains.
enum { STORY_RESULT_ATTEMPTS = 4 };

static jarCampaignWriteResult_t WritePartySave(int slot, jarCampaignSave_t *next, const void *world,
                                                const jarCampaignSave_t *expected) {
    const jarCampaignSave_t *retry = slot == story.retrySlot ? &story.save : NULL;
    char *stamp = next == &story.result ? story.resultStamp : NULL;
    const jarCampaignWriteResult_t result = JAR_CS_WriteTracked(story.party,slot,next,world,expected,
                                                               story.autoPin,retry,stamp);
    // A declined departure returns to the same decision. Only a new
    // autosave that might have committed supersedes the pending debrief.
    if (!slot && next != &story.result && result != JAR_CS_WRITE_FAILED) story.result.progress.selecting = 0;
    if (result == JAR_CS_WRITE_UNCERTAIN) {
        // A complete marker may already be on disk. Do not change live
        // rules, advertise success or spend another bank on a blind retry.
        if (slot == story.retrySlot) story.retryUncertain = qtrue;
        // A failed autosave can pin the last confirmed bank while the
        // current retry target is a different, manual slot.
        RememberCheckpoint(story.retrySlot,&story.save,story.retryUncertain);
        trap->Print("Campaign could not confirm the save in slot %i.\n",slot);
        trap->SendServerCommand(-1,"print \"Could not verify the new save. Check the slot before loading it.\n\"");
    } else if (result == JAR_CS_WRITE_VERIFIED) {
        RememberCheckpoint(slot,next,qfalse);
    }
    return result;
}

static void AdoptProgress(const jarCampaignSave_t *next) {
    story.retryUncertain = qfalse;
    if (next->indexPending) JAR_CS_RefreshIndex(story.party,0);
    // Keep the retry slot paired with this verified generation, including
    // the debrief autosave made after loading or writing a manual slot.
    if (next == &story.result && story.resultAttempts > 1) {
        // Debrief already applied the progress. A delayed confirmation
        // must not remove new profiles, undo a disconnect export or
        // rewind the live shot counter to the frozen snapshot.
        story.save.players = next->players;
        story.save.worldVersion = story.save.worldBytes = 0;
        story.save.generation = next->generation;
        story.save.sealCRC = next->sealCRC;
        story.save.recovered = next->recovered;
        story.save.indexPending = next->indexPending;
    } else story.save = *next;
    story.retrySlot = 0;
}

static qboolean SaveResult(const jarCampaignSave_t *capture) {
    jarCampaignSave_t *result = &story.result;
    if (capture) {
        *result = *capture;
        *story.resultStamp = 0;
        story.resultAttempts = 0;
    }
    if (!result->progress.selecting && !result->progress.ending) return qfalse;
    story.resultNext = level.time + 1000;
    ++story.resultAttempts;
    if (*story.resultStamp) {
        // The marker might already be complete. Subsequent attempts
        // only recheck it, even if somebody else has since joined.
        if (!JAR_CS_ConfirmResult(story.party,story.resultStamp,result)) return qfalse;
        *story.autoPin = 0;
        RememberCheckpoint(0,result,qfalse);
    } else if (WritePartySave(0,result,NULL,NULL) != JAR_CS_WRITE_VERIFIED) return qfalse;
    AdoptProgress(result);
    result->progress.selecting = result->progress.ending = 0;
    return qtrue;
}

static void RetryResult(void) {
    const qboolean ending = story.result.progress.ending != 0;
    if ((!ending && !story.result.progress.selecting) || story.changing || story.loadSlot >= 0 ||
        level.time < story.resultNext || story.resultAttempts >= STORY_RESULT_ATTEMPTS) return;
    const qboolean saved = SaveResult(NULL);
    if (!saved && story.resultAttempts < STORY_RESULT_ATTEMPTS) return;
    if (ending) {
        if (saved) {
            trap->Print("Campaign final save recovered.\n");
            trap->SendServerCommand(-1,"cp \"Campaign result saved.\"");
        } else trap->SendServerCommand(-1,"print \"The campaign result could not be verified.\n\"");
        UpdateMenu();
    } else {
        // The mission menu stays usable, including a choice already in
        // flight. Only the finale needs a new serial for the retry button.
        if (saved) {
            trap->Print("Campaign debrief save recovered.\n");
            trap->SendServerCommand(-1,"print \"Mission result saved.\n\"");
        } else {
            trap->Print("Campaign debrief save held.\n");
            trap->SendServerCommand(-1,"print \"The mission result could not be saved. The next departure will try again.\n\"");
        }
    }
}
