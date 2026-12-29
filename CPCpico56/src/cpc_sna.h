#ifndef CPC_SNA_H
#define CPC_SNA_H

#ifdef __cplusplus
extern "C" {
#endif

/* Save current CPC state to a Caprice32 v2 .SNA file on SD card. Returns 0 on success. */
int cpc_sna_save(const char *path);

/* Load a Caprice32 v1/v2/v3 .SNA snapshot from SD card. Returns 0 on success. */
int cpc_sna_load(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* CPC_SNA_H */
