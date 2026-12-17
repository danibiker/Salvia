/*  Copyright 2004-2008, 2013 Theo Berkau
    Copyright 2005 Joost Peters
    Copyright 2005-2006 Guillaume Duhamel

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/
/*
        Copyright 2019 devMiyax(smiyaxdev@gmail.com)

This file is part of YabaSanshiro.

        YabaSanshiro is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

YabaSanshiro is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

        You should have received a copy of the GNU General Public License
along with YabaSanshiro; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

/*! \file cdbase.c
    \brief Dummy and ISO, BIN/CUE, MDS CD Interfaces
*/
#define _GNU_SOURCE
#include <string.h>
#ifndef WIN32
#include <strings.h>
#include <dirent.h>
#endif
#include <stdlib.h>
#include <assert.h>
#include <ctype.h>
#include <wchar.h>
#include "cdbase.h"
#include "error.h"
#include "debug.h"
#include "threads.h"
#include "yabause.h"

void YuiMsg(const char *format, ...);   /* libretro.c */
#include "yab_prof.h"   /* [yabause] YAB_DIAG_ENABLED: the [CDREAD] diagnostics and their clock reads */
#if YAB_DIAG_ENABLED
#define ISO_DIAG_TICKS() YabauseGetTicks()
#else
#define ISO_DIAG_TICKS() 0
#endif

static int LoadCHD(const char *chd_filename, FILE *iso_file);
static int ISOCDReadSectorFADFromCHD(u32 FAD, void *buffer);
static void ChdClose(void);   /* [yabause] closes the CHD of the disc (ISOCDDeInit, disc change) */
static int LoadBinCueMultiFile(const char *cuefilename, FILE *iso_file);
static int LoadBinCue(const char *cuefilename, FILE *iso_file);
int checkCHD(const char *filename );

// Remove this for now, execution on windows fails because of it
// #include "streams/file_stream_transforms.h"
#ifndef HAVE_STRICMP
#ifdef HAVE_STRCASECMP
#define stricmp strcasecmp
#endif
#endif

#if defined(ANDROID)
// Android 11 does not allow access file directory
#include <unistd.h> // for dup()
FILE* idiocy_fopen_fd(const char* fname, const char * mode) {
  if (strstr(fname, "/proc/self/fd/") == fname) {
    int fd = atoi(fname + 14);
    if (fd != 0) {
      // Why dup(fd) below: if we called fdopen() on the
      // original fd value, and the native code closes
      // and tries re-open that file, the second fdopen(fd)
      // would fail, return NULL - after closing the
      // original fd received from Android, it's no longer valid.
      FILE *fp = fdopen(dup(fd), mode);
      // Why rewind(fp): if the native code closes and
      // opens again the file, the file read/write position
      // would not change, because with dup(fd) it's still
      // the same file...
      rewind(fp);
      return fp;
    }
  }
  return fopen(fname, mode);
}

#define fopen idiocy_fopen_fd

#endif


#ifndef HAVE_WFOPEN
/* Own name, so it does not clash with a C library that declares _wfopen
   (MSVC, the Xbox 360 XDK, mingw). */
#define _wfopen yab_wfopen
static char * wcsdupstr(const wchar_t * path)
{
   char * mbs;
   size_t len = wcstombs(NULL, path, 0);
   if (len == (size_t) -1) return NULL;

   mbs = malloc(len);
   len = wcstombs(mbs, path, len);
   if (len == (size_t) -1)
   {
      free(mbs);
      return NULL;
   }

   return mbs;
}

static FILE * _wfopen(const wchar_t *wpath, const wchar_t *wmode)
{
   FILE * fd;
   char * path;
   char * mode;

   path = wcsdupstr(wpath);
   if (path == NULL) return NULL;

   mode = wcsdupstr(wmode);
   if (mode == NULL)
   {
      free(path);
      return NULL;
   }

   fd = fopen(path, mode);

   free(path);
   free(mode);

   return fd;
}
#endif

//////////////////////////////////////////////////////////////////////////////

// Contains the Dummy and ISO CD Interfaces

static int DummyCDInit(const char *);
static void DummyCDDeInit(void);
static int DummyCDGetStatus(void);
static s32 DummyCDReadTOC(u32 *);
static int DummyCDReadSectorFAD(u32, void *);
static void DummyCDReadAheadFAD(u32);
static void DummyCDSetStatus(int status );

CDInterface DummyCD = {
CDCORE_DUMMY,
"Dummy CD Drive",
DummyCDInit,
DummyCDDeInit,
DummyCDGetStatus,
DummyCDReadTOC,
DummyCDReadSectorFAD,
DummyCDReadAheadFAD,
DummyCDSetStatus,
};

static int ISOCDInit(const char *);
static void ISOCDDeInit(void);
static int ISOCDGetStatus(void);
static s32 ISOCDReadTOC(u32 *);
static int ISOCDReadSectorFAD(u32, void *);
static void ISOCDReadAheadFAD(u32);
static void ISOCDSetStatus(int status);

CDInterface ISOCD = {
CDCORE_ISO,
"ISO-File Virtual Drive",
ISOCDInit,
ISOCDDeInit,
ISOCDGetStatus,
ISOCDReadTOC,
ISOCDReadSectorFAD,
ISOCDReadAheadFAD,
ISOCDSetStatus,
};

static int dmy_status = 2;
//////////////////////////////////////////////////////////////////////////////
// Dummy Interface
//////////////////////////////////////////////////////////////////////////////

static int DummyCDInit(UNUSED const char *cdrom_name)
{
	// Initialization function. cdrom_name can be whatever you want it to
	// be. Obviously with some ports(e.g. the dreamcast port) you probably
	// won't even use it.
	return 0;
}

//////////////////////////////////////////////////////////////////////////////

static void DummyCDDeInit(void)
{
	// Cleanup function. Enough said.
}

//////////////////////////////////////////////////////////////////////////////

static int DummyCDGetStatus(void)
{
	// This function is called periodically to see what the status of the
	// drive is.
	//
	// Should return one of the following values:
	// 0 - CD Present, disc spinning
	// 1 - CD Present, disc not spinning
	// 2 - CD not present
	// 3 - Tray open
	//
	// If you really don't want to bother too much with this function, just
	// return status 0. Though it is kind of nice when the bios's cd
	// player, etc. recognizes when you've ejected the tray and popped in
	// another disc.

	return dmy_status;
}

static void DummyCDSetStatus(int status){
  dmy_status = status;
  if (dmy_status != 3) {
    dmy_status = 2;
  }
	return;
}

//////////////////////////////////////////////////////////////////////////////

static s32 DummyCDReadTOC(UNUSED u32 *TOC)
{
	// The format of TOC is as follows:
	// TOC[0] - TOC[98] are meant for tracks 1-99. Each entry has the
	// following format:
	// bits 0 - 23: track FAD address
	// bits 24 - 27: track addr
	// bits 28 - 31: track ctrl
	//
	// Any Unused tracks should be set to 0xFFFFFFFF
	//
	// TOC[99] - Point A0 information
	// Uses the following format:
	// bits 0 - 7: PFRAME(should always be 0)
	// bits 7 - 15: PSEC(Program area format: 0x00 - CDDA or CDROM,
	//                   0x10 - CDI, 0x20 - CDROM-XA)
	// bits 16 - 23: PMIN(first track's number)
	// bits 24 - 27: first track's addr
	// bits 28 - 31: first track's ctrl
	//
	// TOC[100] - Point A1 information
	// Uses the following format:
	// bits 0 - 7: PFRAME(should always be 0)
	// bits 7 - 15: PSEC(should always be 0)
	// bits 16 - 23: PMIN(last track's number)
	// bits 24 - 27: last track's addr
	// bits 28 - 31: last track's ctrl
	//
	// TOC[101] - Point A2 information
	// Uses the following format:
	// bits 0 - 23: leadout FAD address
	// bits 24 - 27: leadout's addr
	// bits 28 - 31: leadout's ctrl
	//
	// Special Note: To convert from LBA/LSN to FAD, add 150.

	return 0;
}

//////////////////////////////////////////////////////////////////////////////

static int DummyCDReadSectorFAD(UNUSED u32 FAD, void * buffer)
{
	// This function is supposed to read exactly 1 -RAW- 2352-byte sector
	// at the specified FAD address to buffer. Should return true if
	// successful, false if there was an error.
	//
	// Special Note: To convert from FAD to LBA/LSN, minus 150.
	//
	// The whole process needed to be changed since I need more control
	// over sector detection, etc. Not to mention it means less work for
	// the porter since they only have to implement raw sector reading as
	// opposed to implementing mode 1, mode 2 form1/form2, -and- raw
	// sector reading.

	memset(buffer, 0, 2352);

	return 1;
}

//////////////////////////////////////////////////////////////////////////////

static void DummyCDReadAheadFAD(UNUSED u32 FAD)
{
	// This function is called to tell the driver which sector (FAD
	// address) is expected to be read next. If the driver supports
	// read-ahead, it should start reading the given sector in the
	// background while the emulation continues, so that when the
	// sector is actually read with ReadSectorFAD() it'll be available
	// immediately. (Note that there's no guarantee this sector will
	// actually be requested--the emulated CD might be stopped before
	// the sector is read, for example.)
	//
	// This function should NOT block. If the driver can't perform
	// asynchronous reads (or you just don't want to bother handling
	// them), make this function a no-op and just read sectors
	// normally.
}

//////////////////////////////////////////////////////////////////////////////
// ISO Interface
//////////////////////////////////////////////////////////////////////////////

typedef struct
{
   u8 ctl_addr;
   u32 fad_start;
   u32 fad_end;
   u32 file_offset;
   u32 sector_size;
   FILE *fp;
   int file_size;
   int file_id;
   int interleaved_sub;
   char* filename;
   u32 frames;
   u32 extraframes;
   u32 pregap;
   u32 postgap;
   u32 physframeofs;
   u32 chdframeofs;
   u32 logframeofs;
} track_info_struct;

typedef struct
{
   u32 fad_start;
   u32 fad_end;
   track_info_struct *track;
   int track_num;
} session_info_struct;

typedef struct
{
   int session_num;
   session_info_struct *session;
} disc_info_struct;

#pragma pack(push, 1)
typedef struct
{
   u8 signature[16];
   u8 version[2];
   u16 medium_type;
   u16 session_count;
   u16 unused1[2];
   u16 bca_length;
   u32 unused2[2];
   u32 bca_offset;
   u32 unused3[6];
   u32 disk_struct_offset;
   u32 unused4[3];
   u32 sessions_blocks_offset;
   u32 dpm_blocks_offset;
   u32 enc_key_offset;
} mds_header_struct;

typedef struct
{
   s32 session_start;
   s32 session_end;
   u16 session_number;
   u8 total_blocks;
   u8 leadin_blocks;
   u16 first_track;
   u16 last_track;
   u32 unused;
   u32 track_blocks_offset;
} mds_session_struct;

typedef struct
{
   u8 mode;
   u8 subchannel_mode;
   u8 addr_ctl;
   u8 unused1;
   u8 track_num;
   u32 unused2;
   u8 m;
   u8 s;
   u8 f;
   u32 extra_offset;
   u16 sector_size;
   u8 unused3[18];
   u32 start_sector;
   u64 start_offset;
   u8 session;
   u8 unused4[3];
   u32 footer_offset;
   u8 unused5[24];
} mds_track_struct;

typedef struct
{
   u32 filename_offset;
   u32 is_widechar;
   u32 unused1;
   u32 unused2;
} mds_footer_struct;

#pragma pack(pop)

#define CCD_MAX_SECTION 20
#define CCD_MAX_NAME 30
#define CCD_MAX_VALUE 20

typedef struct
{
	char section[CCD_MAX_SECTION];
	char name[CCD_MAX_NAME];
	char value[CCD_MAX_VALUE];
} ccd_dict_struct;

typedef struct
{
	ccd_dict_struct *dict;
	int num_dict;
} ccd_struct;

static const s8 syncHdr[12] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
enum IMG_TYPE { IMG_NONE, IMG_ISO, IMG_BINCUE, IMG_MDS, IMG_CCD, IMG_CHD, IMG_NRG };
enum IMG_TYPE imgtype = IMG_ISO;
static u32 isoTOC[102];
static disc_info_struct disc;
static int iso_cd_status = 0;

static int current_file_id = 0;

#define MSF_TO_FAD(m,s,f) ((m * 4500) + (s * 75) + f)

//////////////////////////////////////////////////////////////////////////////
static int shallBeEscaped(char c) {
  return ((c=='\\'));
}

static int charToEscape(char *buffer) {
  int i;
  int ret = 0;
  for (i=0; i<strlen(buffer); i++) {
    if(shallBeEscaped(buffer[i])) ret++;
  }
  return ret;
}

#ifndef WIN32
static FILE* fopenInPath(char* filename, char* path){
  int nbFiles,i,k;
  char* tmp;
  int l = strlen(filename) + 2;
  struct dirent **fileListTemp;
  nbFiles = scandir(path, &fileListTemp, NULL, alphasort);
  for(i = 0; i < nbFiles; i++){
    if (strncasecmp(filename, fileListTemp[i]->d_name, l) == 0) {
      int p= (l + charToEscape(filename) + charToEscape(path)+strlen(path));
      char* filepath = malloc(p*sizeof(char));
      tmp = filepath;
      for (k=0; k<strlen(path); k++) {
        if (shallBeEscaped(path[k])) *tmp++='\\';
           *tmp++ = path[k];
      }
      *tmp++ = '/';
      for (k=0; k<strlen(fileListTemp[i]->d_name); k++) {
        if (shallBeEscaped(fileListTemp[i]->d_name[k])) *tmp++='\\';
           *tmp++ = fileListTemp[i]->d_name[k];
      }
      *tmp++ = '\0';
      return fopen(filepath,"rb");
    }
  }
  return NULL;

}
#else
static FILE* fopenInPath(char* filename, char* path){
  int l = strlen(filename)+2;
  int k;
  char* filepath = malloc((l + charToEscape(filename) + charToEscape(path)+strlen(path))*sizeof(char));
  char* tmp;
  tmp = filepath;
  for (k=0; k<strlen(path); k++) {
    if (shallBeEscaped(path[k])) *tmp++='\\';
    *tmp++ = path[k];
  }
  *tmp++ = '\\';
  for (k=0; k<strlen(filename); k++) {
    if (shallBeEscaped(filename[k])) *tmp++='\\';
    *tmp++ = filename[k];
  }
  *tmp++ = '\0';
  return fopen(filepath,"rb");
}
#endif

/* [yabause] A FILE entry relative to the cue with subfolders ("ko97\...(Track 01).bin" in King of
   Fighters '97): try it from the folder of the cue before trimming it to the bare file name. Both
   separators are accepted and written as the one of the platform. */
static FILE* fopenCueRelative(const char* rel, const char* cue)
{
   const char *end = NULL, *c;
   char *full;
   size_t n, k;
   FILE *f;
   for (c = cue; *c; c++)
      if (*c == '/' || *c == '\\')
         end = c;
   if (end == NULL || rel[0] == '\0')
      return NULL;
   n = (size_t)(end - cue) + 1;
   full = (char*)malloc(n + strlen(rel) + 1);
   if (full == NULL)
      return NULL;
   memcpy(full, cue, n);
   strcpy(full + n, rel);
   for (k = n; full[k]; k++)
   {
#ifdef WIN32
      if (full[k] == '/') full[k] = '\\';
#else
      if (full[k] == '\\') full[k] = '/';
#endif
   }
   f = fopen(full, "rb");
   free(full);
   return f;
}

static FILE* OpenFile(char* buffer, const char* cue) {
   char *filename, *endofpath;
   char *path;
   int tmp;
   FILE *ret_file = NULL;
   // Now go and open up the image file, figure out its size, etc.
   if ((ret_file = fopen(buffer, "rb")) == NULL &&
       (ret_file = fopenCueRelative(buffer, cue)) == NULL)   /* [yabause] */
   {
      // Ok, exact path didn't work. Let's trim the path and try opening the
      // file from the same directory as the cue.

      // find the start of filename
      filename = buffer;
      for (tmp=0; tmp < strlen(buffer); tmp++)
      {
         if ((buffer[tmp] == '/') || (buffer[tmp] == '\\'))
           filename = &buffer[tmp+1];
      }

      // append directory of cue file with bin filename
      // find end of path
      endofpath = (char*)cue;
      for (tmp=0; tmp < strlen(cue); tmp++)
      {
         if ((cue[tmp] == '/') || (cue[tmp] == '\\'))
           endofpath = (char*)&cue[tmp];
      }

      if ((path = (char *)calloc((endofpath - cue +1)*sizeof(char), 1)) == NULL)
      {
         return NULL;
      }
      strncpy(path, cue, endofpath - cue);

      // Let's give it another try
      ret_file = fopenInPath(filename, path);
      free(path);
      if (ret_file == NULL)
      {
         YabSetError(YAB_ERR_FILENOTFOUND, buffer);
      }
   }
   return ret_file;
}

static int LoadBinCue(const char *cuefilename, FILE *iso_file)
{
  long size;
  char *temp_buffer, *temp_buffer2;
  unsigned int track_num;
  unsigned int indexnum, min, sec, frame;
  unsigned int pregap = 0;
  char *p, *p2;
  track_info_struct trk[100];
  int file_size;
  int i;
  FILE * bin_file;
  int matched = 0;

  memset(trk, 0, sizeof(trk));
  disc.session_num = 1;
  disc.session = malloc(sizeof(session_info_struct) * disc.session_num);
  if (disc.session == NULL)
  {
    YabSetError(YAB_ERR_MEMORYALLOC, NULL);
    return -1;
  }

  fseek(iso_file, 0, SEEK_END);
  size = ftell(iso_file);

  if (size <= 0)
  {
    YabSetError(YAB_ERR_FILEREAD, cuefilename);
    return -1;
  }

  fseek(iso_file, 0, SEEK_SET);

  // Allocate buffer with enough space for reading cue
  if ((temp_buffer = (char *)calloc(size, 1)) == NULL)
    return -1;

  // Skip image filename
  if (fscanf(iso_file, "FILE \"%*[^\"]\" %*s\r\n") == EOF)
  {
    free(temp_buffer);
    return -1;
  }

  // Time to generate TOC
  for (;;)
  {
    // Retrieve a line in cue
    if (fscanf(iso_file, "%s", temp_buffer) == EOF)
      break;

    // Figure out what it is
    if (strncmp(temp_buffer, "TRACK", 5) == 0)
    {
      // Handle accordingly
      if (fscanf(iso_file, "%d %[^\r\n]\r\n", &track_num, temp_buffer) == EOF)
        break;

      if (strncmp(temp_buffer, "MODE1", 5) == 0 ||
        strncmp(temp_buffer, "MODE2", 5) == 0)
      {
        // Figure out the track sector size
        trk[track_num - 1].sector_size = atoi(temp_buffer + 6);
        trk[track_num - 1].ctl_addr = 0x41;
      }
      else if (strncmp(temp_buffer, "AUDIO", 5) == 0)
      {
        // Update toc entry
        trk[track_num - 1].sector_size = 2352;
        trk[track_num - 1].ctl_addr = 0x01;
      }
    }
    else if (strncmp(temp_buffer, "INDEX", 5) == 0)
    {
      // Handle accordingly

      if (fscanf(iso_file, "%d %d:%d:%d\r\n", &indexnum, &min, &sec, &frame) == EOF)
        break;

      if (indexnum == 1)
      {
        // Update toc entry
        trk[track_num - 1].fad_start = (MSF_TO_FAD(min, sec, frame) + pregap + 150);
        trk[track_num - 1].file_offset = MSF_TO_FAD(min, sec, frame) * trk[track_num - 1].sector_size;
      }
    }
    else if (strncmp(temp_buffer, "PREGAP", 6) == 0)
    {
      if (fscanf(iso_file, "%d:%d:%d\r\n", &min, &sec, &frame) == EOF)
        break;

      pregap += MSF_TO_FAD(min, sec, frame);
    }
    else if (strncmp(temp_buffer, "POSTGAP", 7) == 0)
    {
      if (fscanf(iso_file, "%d:%d:%d\r\n", &min, &sec, &frame) == EOF)
        break;
    }
    else if (strncmp(temp_buffer, "FILE", 4) == 0)
    {
      //YabSetError(YAB_ERR_OTHER, "Unsupported cue format");
      free(temp_buffer);
      fseek(iso_file, 0, SEEK_SET);
      return LoadBinCueMultiFile(cuefilename, iso_file);
    }
  }

  trk[track_num].file_offset = 0;
  trk[track_num].fad_start = 0xFFFFFFFF;

  // Go back, retrieve image filename
  fseek(iso_file, 0, SEEK_SET);
  matched = fscanf(iso_file, "FILE \"%[^\"]\" %*s\r\n", temp_buffer);

  // Now go and open up the image file, figure out its size, etc.
  if ((bin_file = fopen(temp_buffer, "rb")) == NULL &&
      (bin_file = fopenCueRelative(temp_buffer, cuefilename)) == NULL)   /* [yabause] */
  {
    // Ok, exact path didn't work. Let's trim the path and try opening the
    // file from the same directory as the cue.

    // find the start of filename
    p = temp_buffer;

    for (;;)
    {
      if (strcspn(p, "/\\") == strlen(p))
        break;

      p += strcspn(p, "/\\") + 1;
    }

    // append directory of cue file with bin filename
    if ((temp_buffer2 = (char *)calloc(strlen(cuefilename) + strlen(p) + 1, 1)) == NULL)
    {
      free(temp_buffer);
      return -1;
    }

    // find end of path
    p2 = (char *)cuefilename;

    for (;;)
    {
      if (strcspn(p2, "/\\") == strlen(p2))
        break;
      p2 += strcspn(p2, "/\\") + 1;
    }

    // Make sure there was at least some kind of path, otherwise our
    // second check is pretty useless
    if (cuefilename == p2 && temp_buffer == p)
    {
      free(temp_buffer);
      free(temp_buffer2);
      return -1;
    }

    strncpy(temp_buffer2, cuefilename, p2 - cuefilename);
    strcat(temp_buffer2, p);

    // Let's give it another try
    bin_file = fopen(temp_buffer2, "rb");
    free(temp_buffer2);

    if (bin_file == NULL)
    {
      YabSetError(YAB_ERR_FILENOTFOUND, temp_buffer);
      free(temp_buffer);
      return -1;
    }
  }

  fseek(bin_file, 0, SEEK_END);
  file_size = ftell(bin_file);
  fseek(bin_file, 0, SEEK_SET);

  for (i = 0; i < track_num; i++)
  {
    trk[i].fad_end = trk[i + 1].fad_start - 1;
    trk[i].file_id = 0;
    trk[i].fp = bin_file;
    trk[i].file_size = file_size;
  }

  trk[track_num - 1].fad_end = trk[track_num - 1].fad_start + (file_size - trk[track_num - 1].file_offset) / trk[track_num - 1].sector_size;

  disc.session[0].fad_start = 150;
  disc.session[0].fad_end = trk[track_num - 1].fad_end;
  disc.session[0].track_num = track_num;
  disc.session[0].track = malloc(sizeof(track_info_struct) * disc.session[0].track_num);
  if (disc.session[0].track == NULL)
  {
    YabSetError(YAB_ERR_MEMORYALLOC, NULL);
    free(disc.session);
    disc.session = NULL;
    return -1;
  }

  memcpy(disc.session[0].track, trk, track_num * sizeof(track_info_struct));

  // buffer is no longer needed
  free(temp_buffer);

  fclose(iso_file);
  return 0;
}


static int LoadBinCueMultiFile(const char *cuefilename, FILE *iso_file)
{
   long size;
   char* temp_buffer;
   unsigned int track_num;
   unsigned int indexnum, min, sec, frame;
   unsigned int pregap=0;
   track_info_struct trk[100];
   int i;
   int matched = 0;
   FILE *trackfp = NULL;
   int trackfp_size = 0;
   int fad = 0;
   int current_file_id = 0;

   memset(trk, 0, sizeof(trk));
   disc.session_num = 1;
   disc.session = malloc(sizeof(session_info_struct) * disc.session_num);
   if (disc.session == NULL)
   {
      YabSetError(YAB_ERR_MEMORYALLOC, NULL);
      return -1;
   }

   fseek(iso_file, 0, SEEK_END);
   size = ftell(iso_file);

   if(size <= 0)
   {
      YabSetError(YAB_ERR_FILEREAD, cuefilename);
      return -1;
   }

   fseek(iso_file, 0, SEEK_SET);

   // Allocate buffer with enough space for reading cue
   if ((temp_buffer = (char *)calloc(size, 1)) == NULL)
      return -1;

   // Time to generate TOC
   for (;;)
   {
      // Retrieve a line in cue
      if (fscanf(iso_file, "%s", temp_buffer) == EOF)
         break;

      if (strncmp(temp_buffer, "FILE", 4) == 0)
      {
         matched = fscanf(iso_file, " \"%[^\"]\"", temp_buffer);
         trackfp = OpenFile(temp_buffer, cuefilename);
         if (trackfp == NULL) {
           printf("Can not open file %s\n", temp_buffer);
           free(temp_buffer);
           return -1;
         }
         fseek(trackfp, 0, SEEK_END);
         trackfp_size = ftell(trackfp);
         fseek(trackfp, 0, SEEK_SET);
         current_file_id++;
         continue;
      }

      // Figure out what it is
      if (strncmp(temp_buffer, "TRACK", 5) == 0)
      {
         // Handle accordingly
         if (fscanf(iso_file, "%d %[^\r\n]\r\n", &track_num, temp_buffer) == EOF)
            break;

         trk[track_num-1].fp = trackfp;
         trk[track_num-1].file_size = trackfp_size;
         trk[track_num-1].file_id = current_file_id;

         if (track_num == 1) {
           fad += 150; // lead-in
         }

         if (track_num > 1) {
           fad += (trk[track_num-2].file_size-trk[track_num-2].file_offset)/trk[track_num-2].sector_size;
           trk[track_num-2].fad_end = trk[track_num-2].fad_start+(trk[track_num-2].file_size-trk[track_num-2].file_offset)/trk[track_num-2].sector_size;
         }

         if (strncmp(temp_buffer, "MODE1", 5) == 0 ||
            strncmp(temp_buffer, "MODE2", 5) == 0)
         {
            // Figure out the track sector size
            trk[track_num-1].sector_size = atoi(temp_buffer + 6);
            trk[track_num-1].ctl_addr = 0x41;
         }
         else if (strncmp(temp_buffer, "AUDIO", 5) == 0)
         {
            // Update toc entry
            trk[track_num-1].sector_size = 2352;
            trk[track_num-1].ctl_addr = 0x01;
         }
         trk[track_num - 1].fad_start = 0;
      }
      else if (strncmp(temp_buffer, "INDEX", 5) == 0)
      {
         // Handle accordingly

         if (fscanf(iso_file, "%d %d:%d:%d\r\n", &indexnum, &min, &sec, &frame) == EOF)
            break;

         // Data tracks (except first track) ignore pregap
         if (indexnum == 0 && trk[track_num - 1].ctl_addr == 0x41) { 
           fad += MSF_TO_FAD(min, sec, frame) + pregap;
           trk[track_num - 1].fad_start = fad;
           trk[track_num - 1].file_offset = MSF_TO_FAD(min, sec, frame) * trk[track_num - 1].sector_size;
         }

         // Audio tracks jump to pregap
         if (indexnum == 1 && trk[track_num - 1].fad_start == 0 )
         {
            fad += MSF_TO_FAD(min, sec, frame) + pregap;
            trk[track_num - 1].fad_start = fad;
            trk[track_num - 1].file_offset = MSF_TO_FAD(min, sec, frame) * trk[track_num - 1].sector_size;
         }
         
      }
      else if (strncmp(temp_buffer, "PREGAP", 6) == 0)
      {
         if (fscanf(iso_file, "%d:%d:%d\r\n", &min, &sec, &frame) == EOF)
            break;

         pregap += MSF_TO_FAD(min, sec, frame);
      }
      else if (strncmp(temp_buffer, "POSTGAP", 7) == 0)
      {
         if (fscanf(iso_file, "%d:%d:%d\r\n", &min, &sec, &frame) == EOF)
            break;
      }
   }

   trk[track_num].file_offset = 0;
   trk[track_num].fad_start = 0xFFFFFFFF;

   trk[track_num-1].fad_end = trk[track_num-1].fad_start+(trk[track_num-1].file_size-trk[track_num-1].file_offset)/trk[track_num-1].sector_size;

   for (i = 0; i < track_num - 1; i++) {
     trk[i].fad_end = trk[i + 1].fad_start - 1;
   }

   //for (int i =0; i<track_num; i++) printf("Track %d [%d - %d]\n", i+1, trk[i].fad_start, trk[i].fad_end);

   disc.session[0].fad_start = 150;
   disc.session[0].fad_end = trk[track_num-1].fad_end;
   disc.session[0].track_num = track_num;
   disc.session[0].track = malloc(sizeof(track_info_struct) * disc.session[0].track_num);
   if (disc.session[0].track == NULL)
   {
      YabSetError(YAB_ERR_MEMORYALLOC, NULL);
      free(disc.session);
      disc.session = NULL;
      return -1;
   }

   memcpy(disc.session[0].track, trk, track_num * sizeof(track_info_struct));

   fclose(iso_file);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

int LoadMDSTracks(const char *mds_filename, FILE *iso_file, mds_session_struct *mds_session, session_info_struct *session)
{
   int i;
   int track_num=0;
   u32 fad_end = 0;

   session->track = malloc(sizeof(track_info_struct) * mds_session->last_track);
   if (session->track == NULL)
   {
      YabSetError(YAB_ERR_MEMORYALLOC, NULL);
      return -1;
   }
	memset(session->track, 0, sizeof(track_info_struct) * mds_session->last_track);

   for (i = 0; i < mds_session->total_blocks; i++)
   {
      mds_track_struct track;
      FILE *fp=NULL;
      int file_size = 0;

      fseek(iso_file, mds_session->track_blocks_offset + i * sizeof(mds_track_struct), SEEK_SET);
      if (fread(&track, 1, sizeof(mds_track_struct), iso_file) != sizeof(mds_track_struct))
      {
         YabSetError(YAB_ERR_FILEREAD, mds_filename);
         free(session->track);
         return -1;
      }

      if (track.track_num == 0xA2)
         fad_end = MSF_TO_FAD(track.m, track.s, track.f);
      if (!track.extra_offset)
         continue;

      if (track.footer_offset)
      {
         mds_footer_struct footer;
         int found_dupe=0;
         int j;

         // Make sure we haven't already opened file already
         for (j = 0; j < track_num; j++)
         {
            if (track.footer_offset == session->track[j].file_id)
            {
               found_dupe = 1;
               break;
            }
         }

         if (found_dupe)
         {
            fp = session->track[j].fp;
            file_size = session->track[j].file_size;
         }
         else
         {
            fseek(iso_file, track.footer_offset, SEEK_SET);
            if (fread(&footer, 1, sizeof(mds_footer_struct), iso_file) != sizeof(mds_footer_struct))
            {
               YabSetError(YAB_ERR_FILEREAD, mds_filename);
               free(session->track);
               return -1;
            }

            fseek(iso_file, footer.filename_offset, SEEK_SET);
            if (footer.is_widechar)
            {
               wchar_t filename[512];
               wchar_t img_filename[512];
               memset(img_filename, 0, 512 * sizeof(wchar_t));

               if (fwscanf(iso_file, L"%512c", img_filename) != 1)
               {
                  YabSetError(YAB_ERR_FILEREAD, mds_filename);
                  free(session->track);
                  return -1;
               }

               if (wcsncmp(img_filename, L"*.", 2) == 0)
               {
                  wchar_t *ext;
                  swprintf(filename, sizeof(filename)/sizeof(wchar_t), L"%S", mds_filename);
                  ext = wcsrchr(filename, '.');
                  wcscpy(ext, img_filename+1);
               }
               else
                  wcscpy(filename, img_filename);

#if defined(NX) || defined(IOS)
               fp = fopen(filename, L"rb");
#else
               fp = _wfopen(filename, L"rb");
#endif
            }
            else
            {
               char filename[512];
               char img_filename[512];
               memset(img_filename, 0, 512);

               if (fscanf(iso_file, "%512c", img_filename) != 1)
               {
                  YabSetError(YAB_ERR_FILEREAD, mds_filename);
                  free(session->track);
                  return -1;
               }

               if (strncmp(img_filename, "*.", 2) == 0)
               {
                  char *ext;
                  size_t mds_filename_len = strlen(mds_filename);
                  if (mds_filename_len >= 512)
                  {
                     YabSetError(YAB_ERR_FILEREAD, mds_filename);
                     free(session->track);
                     return -1;
                  }
                  strcpy(filename, mds_filename);
                  ext = strrchr(filename, '.');
                  strcpy(ext, img_filename+1);
               }
               else
                  strcpy(filename, img_filename);

               fp = fopen(filename, "rb");
            }

            if (fp == NULL)
            {
               YabSetError(YAB_ERR_FILEREAD, mds_filename);
               free(session->track);
               return -1;
            }

            fseek(fp, 0, SEEK_END);
            file_size = ftell(fp);
            fseek(fp, 0, SEEK_SET);
         }
      }

      session->track[track_num].ctl_addr = (((track.addr_ctl << 4) | (track.addr_ctl >> 4)) & 0xFF);
      session->track[track_num].fad_start = track.start_sector+150;
      if (track_num > 0)
         session->track[track_num-1].fad_end = session->track[track_num].fad_start;
      session->track[track_num].file_offset = track.start_offset;
      session->track[track_num].sector_size = track.sector_size;
      session->track[track_num].fp = fp;
      session->track[track_num].file_size = file_size;
      session->track[track_num].file_id = track.footer_offset;
      session->track[track_num].interleaved_sub = track.subchannel_mode != 0 ? 1 : 0;

      track_num++;
   }

   session->track[track_num-1].fad_end = fad_end;
   session->fad_start = session->track[0].fad_start;
   session->fad_end = fad_end;
   session->track_num = track_num;
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static int LoadMDS(const char *mds_filename, FILE *iso_file)
{
   s32 i;
   mds_header_struct header;

   fseek(iso_file, 0, SEEK_SET);

   if (fread((void *)&header, 1, sizeof(mds_header_struct), iso_file) != sizeof(mds_header_struct))
   {
      YabSetError(YAB_ERR_FILEREAD, mds_filename);
      return -1;
   }
   else if (memcmp(&header.signature,  "MEDIA DESCRIPTOR", sizeof(header.signature)))
   {
      YabSetError(YAB_ERR_OTHER, "Bad MDS header");
      return -1;
   }
   else if (header.version[0] > 1)
   {
      YabSetError(YAB_ERR_OTHER, "Unsupported MDS version");
      return -1;
   }

   if (header.medium_type & 0x10)
   {
      // DVD's aren't supported, not will they ever be
      YabSetError(YAB_ERR_OTHER, "DVD's aren't supported");
      return -1;
   }

   disc.session_num = header.session_count;
   disc.session = malloc(sizeof(session_info_struct) * disc.session_num);
   if (disc.session == NULL)
   {
      YabSetError(YAB_ERR_MEMORYALLOC, NULL);
      return -1;
   }

   for (i = 0; i < header.session_count; i++)
   {
      mds_session_struct session;

      fseek(iso_file, header.sessions_blocks_offset + i * sizeof(mds_session_struct), SEEK_SET);
      if (fread(&session, 1, sizeof(mds_session_struct), iso_file) != sizeof(mds_session_struct))
      {
         free(disc.session);
         YabSetError(YAB_ERR_FILEREAD, mds_filename);
         return -1;
      }

      if (LoadMDSTracks(mds_filename, iso_file, &session, &disc.session[i]) != 0)
         return -1;
   }

   fclose(iso_file);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static int LoadISO(FILE *iso_file)
{
   track_info_struct *track;

   disc.session_num = 1;
   disc.session = malloc(sizeof(session_info_struct) * disc.session_num);
   if (disc.session == NULL)
   {
      YabSetError(YAB_ERR_MEMORYALLOC, NULL);
      return -1;
   }

   disc.session[0].fad_start = 150;
   disc.session[0].track_num = 1;
   disc.session[0].track = malloc(sizeof(track_info_struct) * disc.session[0].track_num);
   if (disc.session[0].track == NULL)
   {
      YabSetError(YAB_ERR_MEMORYALLOC, NULL);
      free(disc.session);
      disc.session = NULL;
      return -1;
   }

	memset(disc.session[0].track, 0, sizeof(track_info_struct) * disc.session[0].track_num);

   track = disc.session[0].track;
   track->ctl_addr = 0x41;
   track->fad_start = 150;
   track->file_offset = 0;
   track->fp = iso_file;
   fseek(iso_file, 0, SEEK_END);
   track->file_size = ftell(iso_file);
   track->file_id = 0;

   if (0 == (track->file_size % 2048))
      track->sector_size = 2048;
   else if (0 == (track->file_size % 2352))
      track->sector_size = 2352;
   else
   {
      YabSetError(YAB_ERR_OTHER, "Unsupported CD image!\n");
      return -1;
   }

   disc.session[0].fad_end = track->fad_end = disc.session[0].fad_start + (track->file_size / track->sector_size);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

char* StripPreSuffixWhitespace(char* string)
{
	char* p;
	for (;;)
	{
		if (string[0] == 0 || !isspace(string[0]))
			break;
		string++;
	}

	if (strlen(string) == 0)
		return string;

	p = string+strlen(string)-1;
	for (;;)
	{
		if (p <= string || !isspace(p[0]))
		{
			p[1] = '\0';
			break;
		}
		p--;
	}

	return string;
}

//////////////////////////////////////////////////////////////////////////////

int LoadParseCCD(FILE *ccd_fp, ccd_struct *ccd)
{
	char text[60], section[CCD_MAX_SECTION], old_name[CCD_MAX_NAME] = "";
	char * start, *end, *name, *value;
	int lineno = 0, error = 0, max_size = 100;

	ccd->dict = (ccd_dict_struct *)malloc(sizeof(ccd_dict_struct)*max_size);
	if (ccd->dict == NULL)
		return -1;

	ccd->num_dict = 0;

	// Read CCD file
	while (fgets(text, sizeof(text), ccd_fp) != NULL)
	{
		lineno++;

		start = StripPreSuffixWhitespace(text);

		if (start[0] == '[')
		{
			// Section
			end = strchr(start+1, ']');
			if (end == NULL)
			{
				// ] missing from section
				error = lineno;
			}
			else
			{
				end[0] = '\0';
				memset(section, 0, sizeof(section));
				strncpy(section, start + 1, sizeof(section));
				old_name[0] = '\0';
			}
		}
		else if (start[0])
		{
			// Name/Value pair
			end = strchr(start, '=');
			if (end)
			{
				end[0] = '\0';
				name = StripPreSuffixWhitespace(start);
				value = StripPreSuffixWhitespace(end + 1);

				memset(old_name, 0, sizeof(old_name));
				strncpy(old_name, name, sizeof(old_name));
				if (ccd->num_dict+1 > max_size)
				{
					max_size *= 2;
					ccd->dict = realloc(ccd->dict, sizeof(ccd_dict_struct)*max_size);
					if (ccd->dict == NULL)
					{
						free(ccd->dict);
						return -2;
					}
				}
				strcpy(ccd->dict[ccd->num_dict].section, section);
				strcpy(ccd->dict[ccd->num_dict].name, name);
				strcpy(ccd->dict[ccd->num_dict].value, value);
				ccd->num_dict++;
			}
			else
				error = lineno;
		}

		if (error)
			break;
	}

	if (error)
	{
		free(ccd->dict);
		ccd->num_dict = 0;
	}

	return error;
}

//////////////////////////////////////////////////////////////////////////////

static int GetIntCCD(ccd_struct *ccd, char *section, char *name)
{
	int i;
	for (i = 0; i < ccd->num_dict; i++)
	{
#if (defined(IOS) || defined(ANDROID))
        if (strcasecmp(ccd->dict[i].section, section) == 0 &&
            strcasecmp(ccd->dict[i].name, name) == 0)
#else
		if (stricmp(ccd->dict[i].section, section) == 0 &&
			 stricmp(ccd->dict[i].name, name) == 0)
#endif
			return strtol(ccd->dict[i].value, NULL, 0);

	}

	return -1;
}

//////////////////////////////////////////////////////////////////////////////

static int LoadCCD(const char *ccd_filename, FILE *iso_file)
{
	int i;
	ccd_struct ccd;
	int num_toc;
	char img_filename[512];
	char *ext;
	FILE *fp;
   size_t ccd_filename_len = strlen(ccd_filename);

   if (ccd_filename_len >= 512)
   {
      YabSetError(YAB_ERR_FILEREAD, ccd_filename);
      return -1;
   }

	strcpy(img_filename, ccd_filename);
	ext = strrchr(img_filename, '.');
	strcpy(ext, ".img");
	fp = fopen(img_filename, "rb");

	if (fp == NULL)
	{
		ext = strrchr(img_filename, '.');
		strcpy(ext, ".iso");
		fp = fopen(img_filename, "rb");
		if (fp == NULL){
			YabSetError(YAB_ERR_FILEREAD, img_filename);
			return -1;
		}
	}

	fseek(iso_file, 0, SEEK_SET);

	// Load CCD file as dictionary
	if (LoadParseCCD(iso_file, &ccd))
	{
		fclose(fp);
		YabSetError(YAB_ERR_FILEREAD, ccd_filename);
		return -1;
	}

	num_toc = GetIntCCD(&ccd, "DISC", "TocEntries");
	disc.session_num = GetIntCCD(&ccd, "DISC", "Sessions");
	if (disc.session_num != 1)
	{
		fclose(fp);
		YabSetError(YAB_ERR_OTHER, "Sessions more than 1 are unsupported");
		return -1;
	}

	disc.session = malloc(sizeof(session_info_struct) * disc.session_num);
	if (disc.session == NULL)
	{
		fclose(fp);
		free(ccd.dict);
		YabSetError(YAB_ERR_MEMORYALLOC, NULL);
		return -1;
	}

	if (GetIntCCD(&ccd, "DISC", "DataTracksScrambled"))
	{
		fclose(fp);
		free(ccd.dict);
		free(disc.session);
		YabSetError(YAB_ERR_OTHER, "CCD Scrambled Tracks not supported");
		return -1;
	}

	// Find track number and allocate
	for (i = 0; i < num_toc; i++)
	{
		char sect_name[64];
		int point;

		sprintf(sect_name, "Entry %d", i);
		point = GetIntCCD(&ccd, sect_name, "Point");

		if (point == 0xA1)
		{
			int ses = GetIntCCD(&ccd, sect_name, "Session");

			disc.session[ses-1].fad_start = 150;
			disc.session[ses-1].track_num=GetIntCCD(&ccd, sect_name, "PMin");;
			disc.session[ses-1].track = (track_info_struct *)malloc(disc.session[ses-1].track_num * sizeof(track_info_struct));
			if (disc.session[ses-1].track == NULL)
			{
				fclose(fp);
				free(ccd.dict);
				free(disc.session);
				YabSetError(YAB_ERR_MEMORYALLOC, NULL);
				return -1;
			}
			memset(disc.session[ses-1].track, 0, disc.session[ses-1].track_num * sizeof(track_info_struct));
		}
	}

	// Load TOC
	for (i = 0; i < num_toc; i++)
	{
		char sect_name[64];
		int ses, point, adr, control, trackno, amin, asec, aframe;
		int alba, zero, pmin, psec, pframe, plba;

		sprintf(sect_name, "Entry %d", i);

		ses = GetIntCCD(&ccd, sect_name, "Session");
		point = GetIntCCD(&ccd, sect_name, "Point");
		adr = GetIntCCD(&ccd, sect_name, "ADR");
		control = GetIntCCD(&ccd, sect_name, "Control");
		trackno = GetIntCCD(&ccd, sect_name, "TrackNo");
		amin = GetIntCCD(&ccd, sect_name, "AMin");
		asec = GetIntCCD(&ccd, sect_name, "ASec");
		aframe = GetIntCCD(&ccd, sect_name, "AFrame");
		alba = GetIntCCD(&ccd, sect_name, "ALBA");
		zero = GetIntCCD(&ccd, sect_name, "Zero");
		pmin = GetIntCCD(&ccd, sect_name, "PMin");
		psec = GetIntCCD(&ccd, sect_name, "PSec");
		pframe = GetIntCCD(&ccd, sect_name, "PFrame");
		plba = GetIntCCD(&ccd, sect_name, "PLBA");

		if(point >= 1 && point <= 99)
		{
			track_info_struct *track=&disc.session[ses-1].track[point-1];
			track->ctl_addr = (control << 4) | adr;
			track->fad_start = MSF_TO_FAD(pmin, psec, pframe);
			if (point >= 2)
			   disc.session[ses-1].track[point-2].fad_end = track->fad_start-1;
			track->file_offset = plba*2352;
			track->sector_size = 2352;
			track->fp = fp;
			track->file_size = (track->fad_end+1-track->fad_start)*2352;
			track->file_id = 0;
			track->interleaved_sub = 0;
		}
		else if (point == 0xA2)
		{
			disc.session[ses-1].fad_end = MSF_TO_FAD(pmin, psec, pframe);
			disc.session[ses-1].track[disc.session[ses-1].track_num-1].fad_end = disc.session[ses-1].fad_end;
		}
	}

	fclose(iso_file);

	return 0;
}

//////////////////////////////////////////////////////////////////////////////

void BuildTOC()
{
   int i;
   session_info_struct *session=&disc.session[0];

   for (i = 0; i < session->track_num; i++)
   {
      track_info_struct *track=&disc.session[0].track[i];
      isoTOC[i] = (track->ctl_addr << 24) | track->fad_start;
   }

   isoTOC[99] = (isoTOC[0] & 0xFF000000) | 0x010000;
   isoTOC[100] = (isoTOC[session->track_num - 1] & 0xFF000000) | (session->track_num << 16);
   isoTOC[101] = (isoTOC[session->track_num - 1] & 0xFF000000) | session->fad_end;
}

#if (defined(IOS) || defined(ANDROID))
#define stricmp strcasecmp
#endif
//////////////////////////////////////////////////////////////////////////////

static int ISOCDInit(const char * iso) {
   char header[6];
   char *ext;
   int ret;
   FILE *iso_file;
   size_t num_read = 0;
   memset(isoTOC, 0xFF, 0xCC * 2);
   memset(&disc, 0, sizeof(disc));
   iso_cd_status = 0;

   if (!iso)
      return -1;

   if (!(iso_file = fopen(iso, "rb")))
   {
      YabSetError(YAB_ERR_FILENOTFOUND, (char *)iso);
      return -1;
   }

   num_read = fread((void *)header, 1, 6, iso_file);
   ext = strrchr(iso, '.');
   if (ext == NULL) {
     // read header
     if (checkCHD(iso) == 0) {
       imgtype = IMG_CHD;
       ret = LoadCHD(iso, iso_file);
     }
     else {
       // Assume it's an ISO file
       imgtype = IMG_ISO;
       ret = LoadISO(iso_file);
     }

   }
   else {

     // Figure out what kind of image format we're dealing with
     if (stricmp(ext, ".CUE") == 0)
     {
       // It's a Single BIN/CUE
       imgtype = IMG_BINCUE;
       ret = LoadBinCue(iso, iso_file);
     }
     else if (stricmp(ext, ".MDS") == 0 && strncmp(header, "MEDIA ", sizeof(header)) == 0)
     {
       // It's a MDS
       imgtype = IMG_MDS;
       ret = LoadMDS(iso, iso_file);
     }
     else if (stricmp(ext, ".CCD") == 0)
     {
       // It's a CCD
       imgtype = IMG_CCD;
       ret = LoadCCD(iso, iso_file);
     }
     else if (stricmp(ext, ".CHD") == 0)
     {
       // It's a CCD
       imgtype = IMG_CHD;
       ret = LoadCHD(iso, iso_file);
     }
     else
     {
       // read header
       if (checkCHD(iso) == 0) {
         imgtype = IMG_CHD;
         ret = LoadCHD(iso, iso_file);
       }
       else {
         // Assume it's an ISO file
         imgtype = IMG_ISO;
         ret = LoadISO(iso_file);
       }
     }
   }

   if (ret != 0)
   {
      imgtype = IMG_NONE;

      if (iso_file)
         fclose(iso_file);
      iso_file = NULL;
      return -1;
   }

   BuildTOC();
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] Read-ahead in chunks of ISO_RA_SECTORS sectors, one fseek + fread each (fseek drops the
   stdio buffer: a read per sector cost ~0.5 ms on the Xbox 360 from USB).

   The chunks are read by a thread of their own (YAB_THREAD_CDREAD) ahead of time, so that the
   emulation does not wait for the device (from USB a read could take tens of milliseconds and the
   frame with it):
   - when the emulation takes a sector from a chunk, the chunk that follows it is requested;
   - a seek or play command (ISOCDReadAheadFAD, cs2.c) requests the chunk at its target; the seek
     time of the emulated drive covers the read;
   - a sector in no chunk is read at once on the emulation thread, as before (and the next chunk is
     requested).
   iso_file_mtx keeps the fseek + fread pairs of both threads apart (tracks may share a FILE);
   iso_state_mtx protects the state of the chunks. The buffer of a ready chunk is only rewritten after
   the emulation thread chose it again. */
#define ISO_RA_SECTORS 32
#define ISO_RA_CHUNKS 4
enum { ISO_CH_FREE = 0, ISO_CH_QUEUED, ISO_CH_READY };
static struct
{
   track_info_struct *track;
   u32 fad, n, age;
   int state;
   u32 lock_t, read_t;   /* [yabause] diagnostics: last read of the thread, 1/10 ms */
   u8 buf[ISO_RA_SECTORS * 2448];
} iso_ch[ISO_RA_CHUNKS];

/* [yabause] diagnostics: a read that keeps the emulation more than ISO_SLOW_MS is written to the log
   (at most ISO_SLOW_MAX times) with where the time went */
#define ISO_SLOW_MS 20
#define ISO_SLOW_MAX 24
static int iso_slow_n = 0;
static u32 IsoT10(u64 a, u64 b)
{
   return yabsys.tickfreq ? (u32)((b - a) * 10000 / yabsys.tickfreq) : 0;
}
static u32 iso_ch_clock = 0;
static YabMutex *iso_file_mtx = NULL, *iso_state_mtx = NULL;
static YabEventQueue *iso_ar_queue = NULL;
static int iso_ar_running = 0;

#if defined(_XBOX)
#define ISO_AR_HW_THREAD 3   /* core 1, beside the sound thread (scsp.c: 2); it mostly waits for the device */
#endif

static void *ISOCDReadThread(void *arg)
{
   (void)arg;
#if defined(ISO_AR_HW_THREAD)
   YabThreadSetCurrentThreadAffinityMask(ISO_AR_HW_THREAD);
#endif
   for (;;)
   {
      int k = YabWaitEventQueue(iso_ar_queue);
      size_t got = 0;
      track_info_struct *track;
      u64 t0, t1, t2;
      if (k < 0 || k >= ISO_RA_CHUNKS)
         break;
      track = iso_ch[k].track;   /* set before the request, not changed while QUEUED */
      t0 = ISO_DIAG_TICKS();
      YabThreadLock(iso_file_mtx);
      t1 = ISO_DIAG_TICKS();
      if (fseek(track->fp, track->file_offset + (iso_ch[k].fad - track->fad_start) * track->sector_size, SEEK_SET) == 0)
         got = fread(iso_ch[k].buf, track->sector_size, iso_ch[k].n, track->fp);
      YabThreadUnLock(iso_file_mtx);
      t2 = ISO_DIAG_TICKS();
      YabThreadLock(iso_state_mtx);
      iso_ch[k].lock_t = IsoT10(t0, t1);
      iso_ch[k].read_t = IsoT10(t1, t2);
      iso_ch[k].n = (u32)got;
      iso_ch[k].state = got ? ISO_CH_READY : ISO_CH_FREE;
      YabThreadUnLock(iso_state_mtx);
   }
   return NULL;
}

/* at the first read of a disc; without the thread (it could not start) every chunk is read on the
   emulation thread */
static int iso_ar_started = 0;
static void ISOCDReadThreadStart(void)
{
   if (iso_ar_started)
      return;
   iso_ar_started = 1;
   memset(iso_ch, 0, sizeof(iso_ch));
   if (!iso_file_mtx)
      iso_file_mtx = YabThreadCreateMutex();
   if (!iso_state_mtx)
      iso_state_mtx = YabThreadCreateMutex();
   if (!iso_ar_queue)
      iso_ar_queue = YabThreadCreateQueue(ISO_RA_CHUNKS + 2);
   if (iso_file_mtx && iso_state_mtx && iso_ar_queue)
      iso_ar_running = (YabThreadStart(YAB_THREAD_CDREAD, ISOCDReadThread, NULL) == 0);
}

/* before the files are closed */
static void ISOCDReadThreadStop(void)
{
   if (iso_ar_running)
   {
      YabAddEventQueue(iso_ar_queue, -1);
      YabThreadWait(YAB_THREAD_CDREAD);
      iso_ar_running = 0;
   }
   iso_ar_started = 0;
   memset(iso_ch, 0, sizeof(iso_ch));
   /* [yabause] the thread has stopped: its locks and queue go too (ISOCDReadThreadStart makes them again).
      Salvia loads the core again for every game, and they were left behind each time. */
   YabThreadFreeMutex(iso_file_mtx);
   iso_file_mtx = NULL;
   YabThreadFreeMutex(iso_state_mtx);
   iso_state_mtx = NULL;
   YabThreadFreeQueue(iso_ar_queue);
   iso_ar_queue = NULL;
}

#define ISO_LOCK(m)   do { if (iso_ar_running) YabThreadLock(m); } while (0)
#define ISO_UNLOCK(m) do { if (iso_ar_running) YabThreadUnLock(m); } while (0)

/* chunk holding FAD of track, any state; -1 none. iso_state_mtx held. */
static int ISOCDFindChunk(track_info_struct *track, u32 FAD)
{
   int k;
   for (k = 0; k < ISO_RA_CHUNKS; k++)
      if (iso_ch[k].state != ISO_CH_FREE && iso_ch[k].track == track &&
          FAD >= iso_ch[k].fad && FAD < iso_ch[k].fad + iso_ch[k].n)
         return k;
   return -1;
}

/* a chunk to reuse: free, else the least recently used ready one other than 'keep'; -1 none.
   iso_state_mtx held. */
static int ISOCDVictim(int keep)
{
   int k, v = -1;
   for (k = 0; k < ISO_RA_CHUNKS; k++)
   {
      if (iso_ch[k].state == ISO_CH_FREE)
         return k;
      if (k != keep && iso_ch[k].state == ISO_CH_READY && (v < 0 || iso_ch[k].age < iso_ch[v].age))
         v = k;
   }
   return v;
}

/* request the chunk of track at FAD from the thread, unless a chunk holds it already */
static void ISOCDRequest(track_info_struct *track, u32 FAD, int keep)
{
   int k;
   if (!iso_ar_running || !track->fp || FAD < track->fad_start || FAD > track->fad_end)
      return;
   YabThreadLock(iso_state_mtx);
   if (ISOCDFindChunk(track, FAD) < 0 && (k = ISOCDVictim(keep)) >= 0)
   {
      u32 n = ISO_RA_SECTORS;
      if (FAD + n - 1 > track->fad_end)
         n = track->fad_end - FAD + 1;
      iso_ch[k].track = track;
      iso_ch[k].fad = FAD;
      iso_ch[k].n = n;
      iso_ch[k].age = ++iso_ch_clock;
      iso_ch[k].state = ISO_CH_QUEUED;
      YabThreadUnLock(iso_state_mtx);
      YabAddEventQueue(iso_ar_queue, k);
      return;
   }
   YabThreadUnLock(iso_state_mtx);
}

/* [yabause] diagnostics of a slow read (see ISO_SLOW_MS): how it was served and where the time went */
static void IsoSlow(u32 FAD, u64 ts, const char *how, int wk, u32 lock_t, u32 read_t)
{
#if YAB_DIAG_ENABLED
   u32 tot = IsoT10(ts, YabauseGetTicks());
   int k, q = 0;
   if (tot < ISO_SLOW_MS * 10 || iso_slow_n >= ISO_SLOW_MAX)
      return;
   iso_slow_n++;
   for (k = 0; k < ISO_RA_CHUNKS; k++)
      q += iso_ch[k].state == ISO_CH_QUEUED;
   if (wk >= 0)
   {
      lock_t = iso_ch[wk].lock_t;
      read_t = iso_ch[wk].read_t;
   }
   YuiMsg("[CDREAD] slow sector FAD %u: %u.%u ms, %s; lock %u.%u ms, read %u.%u ms; thread %s, %d queued\n",
          FAD, tot / 10, tot % 10, how, lock_t / 10, lock_t % 10, read_t / 10, read_t % 10,
          iso_ar_running ? "on" : "off", q);
#else
   (void)FAD; (void)ts; (void)how; (void)wk; (void)lock_t; (void)read_t;
#endif
}

static int ISOCDReadAhead(track_info_struct *track, u32 FAD, void *dst, size_t len, size_t at)
{
   int k, wk = -1;
   u64 ts = ISO_DIAG_TICKS(), t1, t2;
   if (!track->fp)
      return 0;
   if (FAD < track->fad_start || FAD > track->fad_end)
   {
      /* [yabause] sector outside the track (currentTrack keeps the last track when the FAD is in
         none, Panzer Dragoon from a .bin): one sector as before the read-ahead; the count of the
         read-ahead would wrap (fad_end - FAD + 1) and fread_s raises an invalid parameter */
      int ok = 0;
      ISO_LOCK(iso_file_mtx);
      t1 = ISO_DIAG_TICKS();
      if (fseek(track->fp, (long)(track->file_offset + ((s32)FAD - (s32)track->fad_start) * (s32)track->sector_size + (s32)at), SEEK_SET) == 0)
         ok = fread(dst, len, 1, track->fp) == 1;
      ISO_UNLOCK(iso_file_mtx);
      t2 = ISO_DIAG_TICKS();
      IsoSlow(FAD, ts, "outside its track, one sector read here", -1, IsoT10(ts, t1), IsoT10(t1, t2));
      return ok;
   }
   ISOCDReadThreadStart();
   for (;;)
   {
      ISO_LOCK(iso_state_mtx);
      k = ISOCDFindChunk(track, FAD);
      if (k < 0 || iso_ch[k].state == ISO_CH_READY)
         break;
      /* the thread is reading it: wait for it rather than read it twice */
      ISO_UNLOCK(iso_state_mtx);
      wk = k;
      YabThreadUSleep(100);
   }
   if (k < 0)
   {
      /* not read ahead: read it now on this thread */
      u32 n = ISO_RA_SECTORS;
      size_t got = 0;
      k = ISOCDVictim(-1);
      ISO_UNLOCK(iso_state_mtx);
      if (k < 0)
      {
         /* every chunk queued (rare): one sector */
         int ok = 0;
         ISO_LOCK(iso_file_mtx);
         t1 = ISO_DIAG_TICKS();
         if (fseek(track->fp, track->file_offset + (FAD - track->fad_start) * track->sector_size + at, SEEK_SET) == 0)
            ok = fread(dst, len, 1, track->fp) == 1;
         ISO_UNLOCK(iso_file_mtx);
         t2 = ISO_DIAG_TICKS();
         IsoSlow(FAD, ts, "all chunks queued, one sector read here", -1, IsoT10(ts, t1), IsoT10(t1, t2));
         return ok;
      }
      if (FAD + n - 1 > track->fad_end)
         n = track->fad_end - FAD + 1;
      /* a FREE or READY chunk is not touched by the thread: fill it without iso_state_mtx */
      iso_ch[k].state = ISO_CH_FREE;
      ISO_LOCK(iso_file_mtx);
      t1 = ISO_DIAG_TICKS();
      if (fseek(track->fp, track->file_offset + (FAD - track->fad_start) * track->sector_size, SEEK_SET) == 0)
         got = fread(iso_ch[k].buf, track->sector_size, n, track->fp);
      ISO_UNLOCK(iso_file_mtx);
      t2 = ISO_DIAG_TICKS();
      IsoSlow(FAD, ts, wk >= 0 ? "waited, then chunk read here" : "not read ahead, chunk read here", -1,
              IsoT10(ts, t1), IsoT10(t1, t2));
      if (got == 0)
         return 0;
      ISO_LOCK(iso_state_mtx);
      iso_ch[k].track = track;
      iso_ch[k].fad = FAD;
      iso_ch[k].n = (u32)got;
      iso_ch[k].state = ISO_CH_READY;
   }
   else if (wk >= 0)
      IsoSlow(FAD, ts, "waited for the thread", wk, 0, 0);
   iso_ch[k].age = ++iso_ch_clock;
   ISO_UNLOCK(iso_state_mtx);
   memcpy(dst, iso_ch[k].buf + (FAD - iso_ch[k].fad) * track->sector_size + at, len);
   /* the chunk after this one */
   ISOCDRequest(track, iso_ch[k].fad + iso_ch[k].n, k);
   return 1;
}

static void ISOCDDeInit(void) {
   int i, j, k;
   ISOCDReadThreadStop();   /* [yabause] read-ahead thread and chunks, before the files are closed */
   if (disc.session)
   {
      for (i = 0; i < disc.session_num; i++)
      {
         if (disc.session[i].track)
         {
            for (j = 0; j < disc.session[i].track_num; j++)
            {
               if (disc.session[i].track[j].fp)
               {
                  fclose(disc.session[i].track[j].fp);

                  // Make sure we don't close the same file twice
                  for (k = j+1; k < disc.session[i].track_num; k++)
                  {
                     if (disc.session[i].track[j].file_id == disc.session[i].track[k].file_id)
                        disc.session[i].track[k].fp = NULL;
                  }
               }
            }
            free(disc.session[i].track);
         }
      }
      free(disc.session);
   }
   ChdClose();   /* [yabause] */
}

//////////////////////////////////////////////////////////////////////////////

static int ISOCDGetStatus(void) {
	if (iso_cd_status == 0){
		return disc.session_num > 0 ? 0 : 2;
	}

	return iso_cd_status;
}

//#define CDCORE_NORMAL 0
//#define CDCORE_NODISC 2
//#define CDCORE_OPEN   3

static void ISOCDSetStatus(int status){
	iso_cd_status = status;
	return;
}

//////////////////////////////////////////////////////////////////////////////

static s32 ISOCDReadTOC(u32 * TOC) {
   memcpy(TOC, isoTOC, 0xCC * 2);

   return (0xCC * 2);
}

//////////////////////////////////////////////////////////////////////////////

track_info_struct *currentTrack = NULL;

static int ISOCDReadSectorFAD(u32 FAD, void *buffer) {
   int i,j;
   size_t num_read = 0;
   int found = 0;
   int offset = 0;

   assert(disc.session);

   if (IMG_CHD == imgtype) {
     return ISOCDReadSectorFADFromCHD(FAD,buffer);
   }

   memset(buffer, 0, 2448);

   for (i = 0; i < disc.session_num; i++)
   {
      for (j = 0; j < disc.session[i].track_num; j++)
      {
         if (FAD >= disc.session[i].track[j].fad_start &&
             FAD <= disc.session[i].track[j].fad_end)
         {
            track_info_struct *track = &disc.session[i].track[j];
            if ((currentTrack != track) || (currentTrack == NULL)){
              currentTrack = track;
              found = 1;
            }
            break;
         }
         if (found == 1) break;
      }
   }

   if (currentTrack == NULL)
   {
      CDLOG("Warning: Sector not found in track list\n");
      return 0;
   }
   offset = currentTrack->file_offset + (FAD-currentTrack->fad_start) * currentTrack->sector_size;
   
   if (currentTrack->sector_size == 2448 && currentTrack->interleaved_sub)
   {
      ISO_LOCK(iso_file_mtx);   /* [yabause] up to the last fread below (read-ahead thread) */
      fseek(currentTrack->fp, offset, SEEK_SET);   /* the other formats go through ISOCDReadAhead */
   }

   if (currentTrack->sector_size == 2448)
   {
      if (!currentTrack->interleaved_sub)
      {
         num_read = ISOCDReadAhead(currentTrack, FAD, buffer, 2448, 0);
      }
      else
      {
         const u16 deint_offsets[] = {
            0, 66, 125, 191, 100, 50, 150, 175, 8, 33, 58, 83,
            108, 133, 158, 183, 16, 41, 25, 91, 116, 141, 166, 75,
            24, 90, 149, 215, 124, 74, 174, 199, 32, 57, 82, 107,
            132, 157, 182, 207, 40, 65, 49, 115, 140, 165, 190, 99,
            48, 114, 173, 239, 148, 98, 198, 223, 56, 81, 106, 131,
            156, 181, 206, 231, 64, 89, 73, 139, 164, 189, 214, 123,
            72, 138, 197, 263, 172, 122, 222, 247, 80, 105, 130, 155,
            180, 205, 230, 255, 88, 113, 97, 163, 188, 213, 238, 147
         };
         u8 subcode_buffer[96 * 3];
         
         num_read = fread(buffer, 2352, 1, currentTrack->fp);

         num_read = fread(subcode_buffer, 96, 1, currentTrack->fp);
         fseek(currentTrack->fp, 2352, SEEK_CUR);
         num_read = fread(subcode_buffer + 96, 96, 1, currentTrack->fp);
         fseek(currentTrack->fp, 2352, SEEK_CUR);
         num_read = fread(subcode_buffer + 192, 96, 1, currentTrack->fp);
         ISO_UNLOCK(iso_file_mtx);
         for (i = 0; i < 96; i++)
            ((u8 *)buffer)[2352+i] = subcode_buffer[deint_offsets[i]];
      }
   }
   else if (currentTrack->sector_size == 2352)
   {
      // Generate subcodes here
      num_read = ISOCDReadAhead(currentTrack, FAD, buffer, 2352, 0);
   }
   else if (currentTrack->sector_size == 2048)
   {
      memcpy(buffer, syncHdr, 12);
      num_read = ISOCDReadAhead(currentTrack, FAD, (char *)buffer + 0x10, 2048, 0);
   }
	return 1;
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] Is the sector at FAD in memory (cs2.c, before a sector of a play)? 0 while the read-ahead
   thread is reading it, or after asking the thread for it. 1 when it is read ahead, when the thread is
   not used for it (no thread, CHD, interleaved subcode, outside the tracks), and after
   ISO_READY_MAX_MS of waiting for one sector, so that a thread that does not answer cannot stop the
   drive for ever (the sector is then read on the emulation thread). */
#define ISO_READY_MAX_MS 2000
int ISOCDSectorReady(u32 FAD)
{
   static u32 wait_fad = 0xFFFFFFFF;
   static u64 wait_t0 = 0;
   track_info_struct *track = NULL;
   int i, j, k, ready;
   if (!iso_ar_running || IMG_CHD == imgtype || !disc.session)
      return 1;
   for (i = 0; i < disc.session_num && !track; i++)
      for (j = 0; j < disc.session[i].track_num; j++)
         if (FAD >= disc.session[i].track[j].fad_start && FAD <= disc.session[i].track[j].fad_end)
         {
            track = &disc.session[i].track[j];
            break;
         }
   if (!track || !track->fp || (track->sector_size == 2448 && track->interleaved_sub))
      return 1;
   YabThreadLock(iso_state_mtx);
   k = ISOCDFindChunk(track, FAD);
   ready = k >= 0 && iso_ch[k].state == ISO_CH_READY;
   YabThreadUnLock(iso_state_mtx);
   if (ready)
   {
      wait_fad = 0xFFFFFFFF;
      return 1;
   }
   if (k < 0)
      ISOCDRequest(track, FAD, -1);
   if (FAD != wait_fad)
   {
      wait_fad = FAD;
      wait_t0 = YabauseGetTicks();
      return 0;
   }
   if (IsoT10(wait_t0, YabauseGetTicks()) >= ISO_READY_MAX_MS * 10)
   {
      wait_fad = 0xFFFFFFFF;
      return 1;
   }
   return 0;
}

/* [yabause] seek or play to FAD (cs2.c): the read-ahead thread reads its chunk during the seek */
static void ISOCDReadAheadFAD(u32 FAD)
{
   int i, j;
   if (IMG_CHD == imgtype || !disc.session)
      return;
   ISOCDReadThreadStart();
   for (i = 0; i < disc.session_num; i++)
      for (j = 0; j < disc.session[i].track_num; j++)
      {
         track_info_struct *track = &disc.session[i].track[j];
         if (FAD >= track->fad_start && FAD <= track->fad_end)
         {
            if (!(track->sector_size == 2448 && track->interleaved_sub))
               ISOCDRequest(track, FAD, -1);
            return;
         }
      }
}

//////////////////////////////////////////////////////////////////////////////

#ifdef HAVE_CHD
#include "libchdr/chd.h"

/* [yabause] CHD images (libchdr), in C89 for the VS2010 and XDK compilers. Every CD frame of a CHD
   is 2352 bytes of sector and 96 of subcode; each track is padded to a multiple of 4 frames.
   Audio is stored with big-endian samples and is returned little-endian, as in a BIN (byte order,
   the same on every host). */
#define CD_MAX_SECTOR_DATA      (2352)
#define CD_MAX_SUBCODE_DATA     (96)
#define CD_FRAME_SIZE           (CD_MAX_SECTOR_DATA + CD_MAX_SUBCODE_DATA)
#define CD_MAX_TRACKS           (99)    /* AFAIK the theoretical limit */
#define CD_TRACK_PADDING 4

typedef struct ChdInfo_ {
  chd_file *chd;
  const chd_header * header;
  u8 * hunk_buffer;
  int current_hunk_id;
} ChdInfo;

static ChdInfo * pChdInfo = NULL;

static void ChdClose(void)
{
  if (pChdInfo == NULL)
    return;
  if (pChdInfo->chd != NULL)
    chd_close(pChdInfo->chd);
  free(pChdInfo->hunk_buffer);
  free(pChdInfo);
  pChdInfo = NULL;
}

int checkCHD(const char *filename ) {

  chd_file *chd;
  chd_error error = chd_open(filename, CHD_OPEN_READ, NULL, &chd);
  if (error != CHDERR_NONE) {
    return -1;
  }
  chd_close(chd);
  return 0;

}

static void ChdTrackType(track_info_struct *t, const char *type)
{
  static const struct { const char *name; u32 size; } types[] = {
    { "MODE1", 2048 }, { "MODE1/2048", 2048 }, { "MODE1_RAW", 2352 }, { "MODE1/2352", 2352 },
    { "MODE2", 2336 }, { "MODE2/2336", 2336 }, { "MODE2_FORM1", 2048 }, { "MODE2/2048", 2048 },
    { "MODE2_FORM2", 2324 }, { "MODE2/2324", 2324 }, { "MODE2_FORM_MIX", 2336 },
    { "MODE2_RAW", 2352 }, { "MODE2/2352", 2352 }
  };
  int i;
  t->ctl_addr = 0x41;
  t->sector_size = 2352;
  if (!strcmp(type, "AUDIO"))
  {
    t->ctl_addr = 0x01;
    return;
  }
  for (i = 0; i < (int)(sizeof(types) / sizeof(types[0])); i++)
  {
    if (!strcmp(type, types[i].name))
    {
      t->sector_size = types[i].size;
      return;
    }
  }
}

static int LoadCHD(const char *chd_filename, FILE *iso_file)
{
  int trak_number;
  char track_type[64];
  char track_subtype[64];
  int frame = 0;
  int pregap = 0;
  char pg_type[64];
  char pg_sub_type[64];
  int postgap = 0;
  const u32 meta_outlen = 4096;
  char *buf;
  u32 resultlen;
  u32 resulttag;
  u8 resultflags;
  static track_info_struct trk[CD_MAX_TRACKS + 1];
  int chd_pg_in_data[CD_MAX_TRACKS + 1];   /* pregap in the data stream (PGTYPE 'V...')? */
  int num_tracks = 0;
  u32 chdofs = 0, physofs = 0, logofs = 150;
  int i;
  chd_error error;

  ChdClose();   /* a disc change: the previous CHD */

  pChdInfo = (ChdInfo *)calloc(1, sizeof(ChdInfo));
  buf = (char *)malloc(meta_outlen);
  if (pChdInfo == NULL || buf == NULL)
  {
    free(buf);
    ChdClose();
    YabSetError(YAB_ERR_MEMORYALLOC, NULL);
    return -1;
  }
  memset(trk, 0, sizeof(trk));
  memset(chd_pg_in_data, 0, sizeof(chd_pg_in_data));

  error = chd_open(chd_filename, CHD_OPEN_READ, NULL, &pChdInfo->chd);
  if (error != CHDERR_NONE) {
    free(buf);
    ChdClose();
    return -1;
  }

  pChdInfo->header = chd_get_header(pChdInfo->chd);

  while (num_tracks < CD_MAX_TRACKS &&
         chd_get_metadata(pChdInfo->chd, 0, num_tracks, buf, meta_outlen - 1, &resultlen, &resulttag, &resultflags) == CHDERR_NONE)  {

    buf[resultlen < meta_outlen ? resultlen : meta_outlen - 1] = 0;
    LOG("track info %s", buf);
    pregap = 0;
    postgap = 0;
    strcpy(pg_type, "NONE");
    switch (resulttag) {
    case CDROM_TRACK_METADATA_TAG:
      sscanf(buf, CDROM_TRACK_METADATA_FORMAT, &trak_number, track_type, track_subtype, &frame);
      break;
    case CDROM_TRACK_METADATA2_TAG:
      sscanf(buf, CDROM_TRACK_METADATA2_FORMAT, &trak_number, track_type, track_subtype, &frame, &pregap, pg_type, pg_sub_type, &postgap);
      break;
    default:
      /* other metadata (GD-ROM, DVD): not a Saturn disc */
      free(buf);
      ChdClose();
      return -1;
    }

    trk[num_tracks].pregap = pregap;
    trk[num_tracks].postgap = postgap;
    chd_pg_in_data[num_tracks] = (pg_type[0] == 'V');

    trk[num_tracks].frames = frame;
    trk[num_tracks].extraframes = ((frame + CD_TRACK_PADDING - 1) / CD_TRACK_PADDING) * CD_TRACK_PADDING - frame;
    ChdTrackType(&trk[num_tracks], track_type);
    num_tracks++;
  }
  free(buf);

  if (num_tracks == 0 || pChdInfo->header == NULL || pChdInfo->header->hunkbytes == 0 ||
      (pChdInfo->header->hunkbytes % CD_FRAME_SIZE) != 0)
  {
    /* no CD tracks: a hard disk or another kind of CHD */
    ChdClose();
    return -1;
  }

  trk[num_tracks].file_offset = 0;
  trk[num_tracks].fad_start = 0xFFFFFFFF;

  for (i = 0; i < num_tracks; i++)
  {
    /* If the pregap is not part of the data stream (PGTYPE without 'V', e.g.
       a cue PREGAP), the logical address still advances across it (as in MAME
       cdrom.cpp: if (!pgdatasize) logofs += pregap). Otherwise every sector of
       the track would be 'pregap' sectors too early (seen with Last Bronx,
       track 2 PREGAP 225 MODE1). */
    const int chdpg_new = trk[i].pregap > 0 && !chd_pg_in_data[i];
    const u32 logofs_old = logofs;
    if (chdpg_new)
      logofs += trk[i].pregap;
    trk[i].fad_start = chdpg_new ? logofs : logofs_old + trk[i].pregap;

    trk[i].physframeofs = physofs;
    trk[i].chdframeofs = chdofs;
    trk[i].logframeofs = logofs;

    logofs += trk[i].frames;
    trk[i].fad_end = logofs;

    physofs += trk[i].frames;

    chdofs += trk[i].frames;
    chdofs += trk[i].extraframes;
  }
  trk[i].logframeofs = logofs;
  trk[i].physframeofs = physofs;
  trk[i].chdframeofs = chdofs;

  disc.session_num = 1;
  disc.session = malloc(sizeof(session_info_struct) * disc.session_num);
  if (disc.session == NULL)
  {
    YabSetError(YAB_ERR_MEMORYALLOC, NULL);
    ChdClose();
    return -1;
  }
  disc.session[0].fad_start = 150;
  disc.session[0].fad_end = trk[num_tracks - 1].fad_end;
  disc.session[0].track_num = num_tracks;
  disc.session[0].track = malloc(sizeof(track_info_struct) * disc.session[0].track_num);
  if (disc.session[0].track == NULL)
  {
    YabSetError(YAB_ERR_MEMORYALLOC, NULL);
    free(disc.session);
    disc.session = NULL;
    ChdClose();
    return -1;
  }

  memcpy(disc.session[0].track, trk, num_tracks * sizeof(track_info_struct));

  pChdInfo->hunk_buffer = (u8 *)malloc(pChdInfo->header->hunkbytes);
  if (pChdInfo->hunk_buffer == NULL || chd_read(pChdInfo->chd, 0, pChdInfo->hunk_buffer) != CHDERR_NONE)
  {
    YabSetError(YAB_ERR_MEMORYALLOC, NULL);
    free(disc.session[0].track);
    free(disc.session);
    disc.session = NULL;
    ChdClose();
    return -1;
  }
  pChdInfo->current_hunk_id = 0;

  /* libchdr keeps its own handle: the one opened by ISOCDInit is not used for a CHD (the tracks
     have no FILE, ISOCDDeInit closes the CHD through ChdClose) */
  if (iso_file)
    fclose(iso_file);
  return 0;
}


static int ISOCDReadSectorFADFromCHD(u32 FAD, void *buffer) {
  int i, j;
  track_info_struct *track = NULL;
  u32 chdlba = 0;
  u32 physlba;
  u32 loglba = FAD;
  u32 hunkid, hunk_offset;
  const u8 *src;

  if (pChdInfo == NULL || pChdInfo->hunk_buffer == NULL)
    return 0;

  for (i = 0; i < disc.session_num && track == NULL; i++)
  {
    // All tracks including the last one of the session: track[j].fad_end
    // bounds every track, while comparing against track[j+1].logframeofs
    // could never match the last track (single-track sessions, e.g.
    // Crime Patrol (USA) (Proto), were never found).
    for (j = 0; j < disc.session[i].track_num; j++)
    {
      if (loglba < disc.session[i].track[j].fad_end) {
        /* FAD lies in a gap of a pregap that is not stored in the image
           and is returned as an empty sector. */
        if (loglba < disc.session[i].track[j].logframeofs) {
          memset(buffer, 0, 2352);
          return 1;
        }
        physlba = disc.session[i].track[j].physframeofs + (loglba - disc.session[i].track[j].logframeofs);
        chdlba = physlba - disc.session[i].track[j].physframeofs + disc.session[i].track[j].chdframeofs;
        track = &disc.session[i].track[j];
        break;
      }
    }
  }

  if (track == NULL)
  {
    CDLOG("Warning: Sector not found in track list");
    return 0;
  }

  hunkid = (chdlba * CD_FRAME_SIZE) / pChdInfo->header->hunkbytes;
  hunk_offset = (chdlba * CD_FRAME_SIZE) % pChdInfo->header->hunkbytes;

  if (pChdInfo->current_hunk_id != (int)hunkid) {
    if (chd_read(pChdInfo->chd, hunkid, pChdInfo->hunk_buffer) != CHDERR_NONE)
    {
      pChdInfo->current_hunk_id = -1;
      memset(buffer, 0, 2352);
      return 0;
    }
    pChdInfo->current_hunk_id = (int)hunkid;
  }
  src = pChdInfo->hunk_buffer + hunk_offset;

  if (track->ctl_addr == 0x01) {
    u32 k;
    for (k = 0; k < track->sector_size; k += 2) {
      ((u8 *)buffer)[k] = src[k + 1];
      ((u8 *)buffer)[k + 1] = src[k];
    }
  }
  else if (track->sector_size == 2048)
  {
    /* cooked sectors: sync, then the user data where a raw MODE1 sector has it; the header
       (address and mode 1) is rebuilt as in a raw sector */
    u32 m = FAD / 4500, s = (FAD / 75) % 60, f = FAD % 75;
    memset(buffer, 0, 2352);
    memcpy(buffer, syncHdr, 12);
    ((u8 *)buffer)[12] = (u8)(((m / 10) << 4) | (m % 10));
    ((u8 *)buffer)[13] = (u8)(((s / 10) << 4) | (s % 10));
    ((u8 *)buffer)[14] = (u8)(((f / 10) << 4) | (f % 10));
    ((u8 *)buffer)[15] = 1;
    memcpy((u8 *)buffer + 0x10, src, 2048);
  }
  else {
    memcpy(buffer, src, track->sector_size);
  }

  return 1;
}

#else /* !HAVE_CHD */

static void ChdClose(void)
{
}

/* Built without libchdr (HAVE_CHD not defined): CHD images are not supported. */
int checkCHD(const char *filename)
{
  (void)filename;
  return -1;
}

static int LoadCHD(const char *chd_filename, FILE *iso_file)
{
  (void)chd_filename;
  (void)iso_file;
  YabSetError(YAB_ERR_OTHER, "CHD images are not supported in this build");
  return -1;
}

static int ISOCDReadSectorFADFromCHD(u32 FAD, void *buffer)
{
  (void)FAD;
  (void)buffer;
  return 0;
}

#endif /* HAVE_CHD */

