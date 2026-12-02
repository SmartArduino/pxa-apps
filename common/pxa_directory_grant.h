// SPDX-License-Identifier: MIT
#pragma once

#include "pxa_fs_roots.h"
#include "pxa_permission.h"
#include "pxa_storage.h"
#include <stdbool.h>
#include <string.h>

/* Reserved above the sequential RPC tokens used by main-loop applications. */
#define PXA_LIBRARY_DIRECTORY_RESTORE UINT64_C(0x4c49424400000001)
#define PXA_LIBRARY_DIRECTORY_PERMISSION (PXA_LIBRARY_DIRECTORY_RESTORE + 1)
#define PXA_LIBRARY_DIRECTORY_ROOT (PXA_LIBRARY_DIRECTORY_RESTORE + 2)
#define PXA_LIBRARY_DIRECTORY_SAVE (PXA_LIBRARY_DIRECTORY_RESTORE + 3)

typedef struct {
    uint64_t permission;
    uint64_t root;
    uint8_t grant[16];
    uint64_t pending;
    bool saved;
    bool picking;
    bool revoked_pending;
} pxa_directory_grant_t;

typedef enum {
    PXA_DIRECTORY_GRANT_IGNORED,
    PXA_DIRECTORY_GRANT_HANDLED,
    PXA_DIRECTORY_GRANT_READY,
    PXA_DIRECTORY_GRANT_FAILED,
    PXA_DIRECTORY_GRANT_REVOKED,
} pxa_directory_grant_event_t;

static const char pxa_directory_grant_key[] = "library.directory";
static const char pxa_directory_permission_name[] = "fs.user-directory";

static inline void pxa_directory_grant_close_root(pxa_directory_grant_t *state) {
    if (state->root) pxa_close_handle(state->root);
    state->root = 0;
}

static inline void pxa_directory_grant_restore(pxa_directory_grant_t *state) {
    if (!state->pending &&
        !pxa_storage_request_get(PXA_LIBRARY_DIRECTORY_RESTORE, pxa_directory_grant_key,
                                 sizeof(pxa_directory_grant_key) - 1))
        state->pending = PXA_LIBRARY_DIRECTORY_RESTORE;
}

static inline int32_t pxa_directory_grant_open(
    pxa_directory_grant_t *state, bool picking, const char *purpose) {
    if (state->pending) return PXA_STATUS_BUSY;
    state->picking = picking;
    int32_t status;
    if (state->permission) {
        status = picking
            ? pxa_fs_request_directory(PXA_LIBRARY_DIRECTORY_ROOT, state->permission,
                purpose, strlen(purpose), PXA_FS_RIGHT_READ | PXA_FS_RIGHT_ENUMERATE, 1)
            : pxa_fs_request_open_grant(PXA_LIBRARY_DIRECTORY_ROOT, state->permission, state->grant);
        if (!status) state->pending = PXA_LIBRARY_DIRECTORY_ROOT;
    } else {
        uint8_t packet[96];
        uint32_t size;
        if (!pxa_permission_build(packet, sizeof(packet), PXA_PERMISSION_ACQUIRE,
                PXA_LIBRARY_DIRECTORY_PERMISSION, pxa_directory_permission_name,
                sizeof(pxa_directory_permission_name) - 1, (const uint8_t *)"read", 4, &size))
            return PXA_STATUS_INVALID_ARGUMENT;
        status = pxa_control_packet(packet, size);
        if (!status) state->pending = PXA_LIBRARY_DIRECTORY_PERMISSION;
    }
    return status;
}

static inline pxa_directory_grant_event_t pxa_directory_grant_event(
    pxa_directory_grant_t *state, const pxa_event_t *event, const char *purpose, int32_t *status) {
    pxa_permission_revoked_t revoked;
    if (pxa_permission_parse_revoked(event, &revoked) &&
        revoked.name_size == sizeof(pxa_directory_permission_name) - 1 &&
        !memcmp(revoked.name, pxa_directory_permission_name, revoked.name_size)) {
        pxa_directory_grant_close_root(state);
        if (state->permission) pxa_close_handle(state->permission);
        state->permission = 0;
        state->revoked_pending = state->pending != 0;
        state->picking = false;
        state->saved = false;
        *status = PXA_STATUS_DENIED;
        return PXA_DIRECTORY_GRANT_REVOKED;
    }
    if (event->token == PXA_LIBRARY_DIRECTORY_SAVE && event->service == PXA_STORAGE_SERVICE)
        return PXA_DIRECTORY_GRANT_HANDLED;
    if (!state->pending || event->token != state->pending) return PXA_DIRECTORY_GRANT_IGNORED;
    state->pending = 0;
    if (state->revoked_pending) {
        state->revoked_pending = false;
        pxa_permission_acquire_result_t permission;
        pxa_fs_root_result_t root;
        if (pxa_permission_parse_acquire(event, event->token, &permission) &&
            !permission.status && permission.handle)
            pxa_close_handle(permission.handle);
        if (pxa_fs_parse_root(event, event->token, &root) && !root.status && root.handle)
            pxa_close_handle(root.handle);
        return PXA_DIRECTORY_GRANT_HANDLED;
    }
    *status = PXA_STATUS_PROTOCOL_ERROR;
    if (event->token == PXA_LIBRARY_DIRECTORY_RESTORE) {
        pxa_storage_get_result_t saved;
        if (!pxa_storage_parse_get(event, event->token, &saved) || saved.status ||
            saved.value.size != sizeof(state->grant))
            return PXA_DIRECTORY_GRANT_HANDLED;
        memcpy(state->grant, saved.value.data, sizeof(state->grant));
        state->saved = true;
        *status = pxa_directory_grant_open(state, false, purpose);
    } else if (event->token == PXA_LIBRARY_DIRECTORY_PERMISSION) {
        pxa_permission_acquire_result_t permission;
        if (pxa_permission_parse_acquire(event, event->token, &permission)) {
            *status = permission.status;
            if (!*status) {
                state->permission = permission.handle;
                *status = pxa_directory_grant_open(state, state->picking, purpose);
            }
        }
    } else if (event->token == PXA_LIBRARY_DIRECTORY_ROOT) {
        pxa_fs_root_result_t root;
        if (pxa_fs_parse_root(event, event->token, &root)) {
            *status = root.status;
            if (*status && !state->picking) pxa_directory_grant_close_root(state);
            if (!*status) {
                pxa_directory_grant_close_root(state);
                state->root = root.handle;
                if (state->picking) {
                    memcpy(state->grant, root.grant_id, sizeof(state->grant));
                    state->saved = true;
                    uint8_t packet[96];
                    (void)pxa_storage_request_set(packet, sizeof(packet), PXA_LIBRARY_DIRECTORY_SAVE,
                        pxa_directory_grant_key, sizeof(pxa_directory_grant_key) - 1,
                        state->grant, sizeof(state->grant));
                }
                return PXA_DIRECTORY_GRANT_READY;
            }
        }
    }
    return *status ? PXA_DIRECTORY_GRANT_FAILED : PXA_DIRECTORY_GRANT_HANDLED;
}
