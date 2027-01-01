/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#ifndef VAULT_PPD_H
#define VAULT_PPD_H

#define VAULT_LEVEL 26 // from which Carlos tells of it, as the quest log has it

// The Imperial Vault (docs/vault.md), saved with the character. A record of its own: v3
// had the two states in struct staffer_ppd, which old saves here have without them.
struct vault_ppd {
    int carlos_state; // the ritual: 0-3 tells, 4 waits for the scroll, 5 has it
    int rouven_state; // 0-4 tells of the curse, 5 waits, 6 they saw the skulls, 7-9 tells of the journal, 10 waits, 11-12 the key, 13 done
};

#endif
