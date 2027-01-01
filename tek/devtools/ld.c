#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <ctype.h>
#include <memory.h>
#include <sys/fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
  
#include "ph.h"

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define O_APPEND        0x00000008      /* set append mode */
#define O_CREAT         0x00000200      /* create if nonexistant */
#define O_TRUNC         0x00000400      /* truncate to zero length */

#define min(A,B)  (A < B ? A : B)

#ifdef TEK4404
#define ftruncate(A,B)	truncf(A);
#define CRTFILE "/lib/Cwrapper.r"
#define LIBPATH "/lib"
#define ntohl(A) (A)
#define ntohs(A) (A)
#define htonl(A) (A)
#define htons(A) (A)
#define off_t int
extern char *basename();

#ifndef __GNUC__
#info ld
#info Version 1.0
#tstmp
#endif

#else
#define CRTFILE "/Users/adambillyard/projects/tek4404/development/mirror2.0_net2.1/lib/Cwrapper.r"
#define LIBPATH "/Users/adambillyard/projects/tek4404/development/mirror2.0_net2.1/lib"

#include <stdlib.h>
#include <unistd.h>
#include <libgen.h>
#define S_IOREAD         S_IROTH         /* backward compatability */
#define S_IOWRITE        S_IWOTH         /* backward compatability */
#define S_IOEXEC         S_IXOTH         /* backward compatability */
#endif

/* MMU page size */
#define TEXTBASE 0x0000
#define PAGESZ 4096

/* Xfer entrypoint */
#define ENTRYPOINT "Start"
#define ENTRYPOINTLEN 5

typedef struct {
    unsigned char magic[2];
    unsigned char dlen1[3];
    unsigned char dlen2[3];
} catalogheader;

typedef struct {
    unsigned char magic;
    char name[22];
} catalogentry;

/* cmd line options */
int reportperf = 0;
int verbose = 0;
int stripsymbols = 0;
int justcat = 0;
time_t totaltime,starttime;

void timing(fmt)
char *fmt;
{
	if (reportperf)
	{
		fprintf(stderr,"\033[32mTIMING: ");
		fprintf(stderr, fmt, time(NULL) - starttime);
		fprintf(stderr,"\033[0m");
	}
}

/* should be the date the concat was created... */
char rcs[64];
int rcslog()
{
  time_t timestamp;
  struct tm *ts;

    timestamp = time(NULL);
    ts = localtime(&timestamp);
    sprintf(rcs, "ld %2.2d-%2.2d-%4.4d %2.2d:%2.2d\n",
        ts->tm_mday, ts->tm_mon+1, ts->tm_year+1900,
        ts->tm_hour, ts->tm_min);

  return strlen(rcs);
}

char cmdline[1024];
int comment(argc, argv)
int argc;
char **argv;
{
int i;

	strcpy(cmdline, "created with: ");
	
	for(i=1; i<argc; i++)
	{
		strcat(cmdline, argv[i]);
		strcat(cmdline, " ");
	}
	strcat(cmdline, "\015");

	return strlen(cmdline);
}

void datacpy(dst, src, len)
int dst;
int src;
int len;
{
	char buffer[4096];
	int n;
	
	while(len > 0)
	{
		n = read(src, buffer, min(len, sizeof(buffer)) );
		write(dst, buffer, n);
		len -= n;
	}
}

typedef struct
{
	char srcfile[64];
	char *content;
	char *relocs;
	char *symbols;
	int textoff,dataoff,bssoff;
	int rounded_textsize,rounded_datasize,rounded_bsssize;
	int used;
	unsigned int *symbolhashes;
	unsigned int *relochashes;
} compileunit;

#define MAXINPUTS 512
compileunit inputs[MAXINPUTS];
int inputcount;

typedef struct
{
	unsigned int namehash;
	short srcunit;
	short segment;
	int finaloffset;
} externalsymbol;

typedef struct
{
	externalsymbol *symbols;
	short symbolcount;
	short symbolmax;
} symbolbucket;

/* 8 buckets */
#define NUMBUCKETS 32
symbolbucket buckets[NUMBUCKETS];

void symbolclear()
{
	int i;

	if (buckets[0].symbols)
	{
		for(i=0; i<NUMBUCKETS; i++)
			buckets[i].symbolcount = 0;
	}
	else
	for(i=0; i<NUMBUCKETS; i++)
	{
		buckets[i].symbolcount = 0;
		buckets[i].symbolmax = 128;
		buckets[i].symbols = (externalsymbol *)malloc(sizeof(externalsymbol) * buckets[i].symbolmax);
    if (buckets[i].symbols == NULL)
    {
      fprintf(stderr, "symbolclear: malloc(%d) fail\n", sizeof(externalsymbol) * buckets[i].symbolmax);
      exit(-1);
    }
	}
}

int symbolcount()
{
	int total = 0;
	int i;

	for(i=0; i<NUMBUCKETS; i++)
	{
		total += buckets[i].symbolcount;
	}
	
	return total;
}

#define HASH_INIT (0x811c9dc5)
#define HASH_PRIME (0x01000193)

unsigned int makehash(name, len)
char *name;
int len;
{
	unsigned int hval,tmp;

	/* generate a hash for this string */
	/* Larson hash */
	hval = HASH_INIT;
	while(len--)
	{
		/* times 101 */
		tmp = hval;
		hval = (hval << 2);
		hval += (hval << 3);
		hval += (hval << 1);
		hval += tmp;
/*		hval = (hval << 6) + (hval << 5) + (hval << 2) + hval;*/
		hval ^= (unsigned int)*name++;
	}

	return hval;
}


int symboladd(unit, hval, segment, finaloffset)
int unit;
unsigned int hval;
int segment;
int finaloffset;
{
	symbolbucket *abucket;
	register int i;
	register externalsymbol *sptr;
	int exists = 0;
  
	{
		/* which bucket are we using? */
		abucket = &buckets[hval & (NUMBUCKETS-1)];
		
		/* do we have it? */
		i = abucket->symbolcount;
		sptr = abucket->symbols;
		while(i--)
		{
      /* fallthru to update any fields */
      if (sptr->namehash == hval)
      {
				/* so we can find previous defn */
        exists = -1 - sptr->srcunit;
        break;
      }
      sptr++;
		}

		/* add it and resize if needed */
		sptr->srcunit = unit;
		sptr->namehash = hval;
		sptr->segment = segment;
		sptr->finaloffset = finaloffset;
		
		abucket->symbolcount++;
		if (abucket->symbolcount >= abucket->symbolmax)
		{
			abucket->symbolmax *= 2;
			abucket->symbols = (externalsymbol *)realloc(abucket->symbols, sizeof(externalsymbol) * abucket->symbolmax);
      if (abucket->symbols == NULL)
      {
        fprintf(stderr, "symboladd: realloc(%d) fail\n", sizeof(externalsymbol) * abucket->symbolmax);
        exit(-2);
      }
		}
	}
	
	return exists;
}

externalsymbol *symbolfind(hval)
unsigned int hval;
{
	symbolbucket *abucket;
	register int i;
	register externalsymbol *sptr;

	{
		/* which bucket are we using? */
		abucket = &buckets[hval & (NUMBUCKETS-1)];

		i = abucket->symbolcount;
		sptr = abucket->symbols;
		while(i--)
		{
			if (sptr->namehash == hval) return sptr;
			sptr++;
		}
	}

	return 0;
}

/* simple set of integers representing compileunit index */
typedef struct
{
	unsigned short members[MAXINPUTS];
	unsigned short lastentry;
} set;

typedef set missingset;

#define USE_BITFIELD

int ismember(results,unit)
set *results;
int unit;
{
	int i;
	
#ifdef USE_BITFIELD
	return results->members[unit >> 4] & (unsigned short)(1 << (unit & 15));
#else
	for(i=0; i<results->lastentry; i++)
	{
		if (results->members[i] == unit)
			return 1;
	}
  return 0;
#endif
}

int addmember(results,unit)
set *results;
int unit;
{
	int i;

#ifdef USE_BITFIELD
	if (results->members[unit >> 4] & (unsigned short)(1 << (unit & 15)))
		return 0;
		
	results->members[unit >> 4] |= (unsigned short)(1 << (unit & 15));
	results->lastentry++;
	return 1;
#else

	for(i=0; i<results->lastentry; i++)
	{
		if (results->members[i] == unit)
			return 0;
	}
	results->members[results->lastentry] = unit;
	results->lastentry++;
	return 1;
#endif
}

/* all missing symbols */
int addmissing(missing, name, len)
missingset *missing;
char *name;
int len;
{
	unsigned int hval;
	int i;

		/* generate a hash for this string */
		hval = HASH_INIT;
		while (len--)
		{
			hval *= HASH_PRIME;
			hval ^= (unsigned int)*name++;
		}

		/* do we have it? */
		for(i=0; i<missing->lastentry; i++)
		{
			if (missing->members[i] == hval)
				return 0;
		}
		missing->members[missing->lastentry] = hval;
		missing->lastentry++;
		
		if (missing->lastentry > 32)
		{
			fprintf(stderr, "too many errors\n");
			exit(-3);
		}

		return 1;
}

void gatherdependence(results, unitid, depth)
set *results;
int unitid;
int depth;
{
PH *header;
char *rd,*endrd;
short kind;
unsigned int *hptr;

	/* append unitid */
	if (!addmember(results, unitid))
		return;
	
	/* find all other dependencies of this unit */
	header = (PH *)inputs[unitid].content;

	if (verbose==2) fprintf(stderr, "%.*s searching %s\n", depth, "  ", inputs[unitid].srcfile);
  depth++;

	hptr = inputs[unitid].relochashes;
  rd = inputs[unitid].relocs;
	endrd = rd + ntohl(header->relocsize);
	while(rd < endrd)
	{
		relocheader rr;

		/* aligned for m68k */
		memcpy(&rr, rd, sizeof(rr));

		kind = ntohs(rr.kind);

    /* follow external symbols */
    if (kind & 0x8000)
    {
      char *name = (char *)(rd + sizeof(rr));
      
      /* lookup symbol */
      externalsymbol *es = symbolfind(*hptr);
      if (es)
      {
        if (verbose==2)
        {
          if (!ismember(results, es->srcunit))
            fprintf(stderr, "%.*s  %s references %s\n", depth, "  ", name, inputs[es->srcunit].srcfile);
        }
        
        if (es->srcunit != unitid)
          gatherdependence(results, es->srcunit, depth+1);
      }
    }

    rd += sizeof(rr);
    rd += ntohs(rr.len);
    hptr++;
	}
}

int symbolemit(out_fd, name, len, segment, finaloffset)
int out_fd;
char *name;
int len;
int segment;
int finaloffset;
{
  int bytes = 0;
	symbolheader sym;
  
  sym.kind = 0;
  sym.offset = htonl(finaloffset);
  sym.segment = htons(segment);
  sym.len = htons(len);
  
  if (verbose==2) fprintf(stderr,"0x%08.8x: %*s\n",finaloffset,len,name);
  
	write(out_fd, &sym, sizeof(symbolheader));
	if (sym.len)
		write(out_fd, name, ntohs(sym.len));
	bytes += sizeof(symbolheader);
	bytes += ntohs(sym.len);

	return bytes;
}

unsigned int *hash_reloc_names(i)
int i;
{
	unsigned int *hashes,*hptr;
	char *rd,*endrd;
	PH *header = (PH *)inputs[i].content;
	int c, d;

	if (ntohl(header->relocsize) == 0)
		return NULL;

	/* walk to find number of entries */
	c = 0;
	rd = inputs[i].relocs;
	endrd = rd + ntohl(header->relocsize);
	while(rd < endrd)
	{
		short len;
		unsigned char *plen = (unsigned char *)&(((relocheader *)rd)->len);
		
		/* can be on odd address */
		len = (plen[0] << 8) | plen[1];
		
		rd += sizeof(relocheader);
		rd += len;

		c++;
	}

	c *= sizeof(int);
	hashes = (unsigned int *)malloc(c);
	if (hashes == NULL)
	{
			fprintf(stderr, "hash_reloc_names: malloc(%d) failed for %s\n", (ntohl(header->relocsize) / (sizeof(relocheader)+4)) * 4, inputs[i].srcfile);
			exit(-2);
	}
	hptr = hashes;
	
	rd = inputs[i].relocs;
	endrd = rd + ntohl(header->relocsize);
	while(rd < endrd)
	{
		char *name;
		short len;
		unsigned int hval;
		unsigned char *plen = (unsigned char *)&(((relocheader *)rd)->len);
		
		/* can be on odd address */
		len = (plen[0] << 8) | plen[1];
		
		name = rd+sizeof(relocheader);
		
		/* generate a hash for this string */
		hval = makehash(name, len);
		
		*hptr++ = hval;

		rd += sizeof(relocheader);
		rd += len;
	}

	return hashes;
}

unsigned int *hash_symbol_names(i)
int i;
{
	unsigned int *hashes,*hptr;
	char *sdata,*endsd;
	PH *header = (PH *)inputs[i].content;
	int c, d;
	
	if (ntohl(header->symbolsize) == 0)
		return NULL;

	/* walk to find number of entries */
	c = 0;
	sdata = inputs[i].symbols;
	endsd = sdata + ntohl(header->symbolsize);
	while(sdata < endsd)
	{
		short len;
		unsigned char *plen = (unsigned char *)&(((symbolheader *)sdata)->len);
		
		/* can be on odd address */
		len = (plen[0] << 8) | plen[1];
		
		sdata += sizeof(symbolheader);
		sdata += len;

		c++;
	}

	c *= sizeof(int);
	hashes = (unsigned int *)malloc(c);
	if (hashes == NULL)
	{
			fprintf(stderr, "hash_symbol_names: malloc(%d) failed for %s\n", (ntohl(header->symbolsize) / (sizeof(symbolheader)+4)) * 4, inputs[i].srcfile);
			exit(-2);
	}
	hptr = hashes;
	
	sdata = inputs[i].symbols;
	endsd = sdata + ntohl(header->symbolsize);
	while(sdata < endsd)
	{
		char *name;
		short len;
		unsigned int hval;
		unsigned char *plen = (unsigned char *)&(((symbolheader *)sdata)->len);
		
		/* can be on odd address */
		len = (plen[0] << 8) | plen[1];
		
		name = sdata+sizeof(symbolheader);
		
		/* generate a hash for this string */
		hval = makehash(name, len);
		
		*hptr++ = hval;

		sdata += sizeof(symbolheader);
		sdata += len;
	}
		
	return hashes;
}

int addinputmodules(filename)
char *filename;
{
	PH header;
	char unitname[64];
	int namelen;
	int fd, n;
	
	fd = open(filename, O_RDONLY);
	if (fd > 0)
	{
		/* read all compile units in file */
		while(1)
		{
			n = read(fd, &header, sizeof(header));
			/* no more units.. */
			if (n != sizeof(header))
				break;

			if (header.magic[0] != 0x05)
			{
				/* appears to be some kind of catalog of symbols... */
				if (header.magic[0] == 0x06)
				{
#ifdef USE_CATALOG
					catalogentry entry;
					catalogheader *ptr = (catalogheader *)&header;
					printf("catalog length: %02.2x%02.2x%02.2x\n",ptr->dlen1[0],ptr->dlen1[1],ptr->dlen1[2] );
					printf("catalog length: %02.2x%02.2x%02.2x\n",ptr->dlen2[0],ptr->dlen2[1],ptr->dlen2[2] );
					
					/* rewind to shorter catalogheader */
					lseek(fd, -sizeof(header)+sizeof(catalogheader), SEEK_CUR);
					n = (ptr->dlen1[0] << 16) + (ptr->dlen1[1] << 8) + ptr->dlen1[2];
					n /= sizeof(catalogentry);
					while(n--)
					{
						read(fd, &entry, sizeof(entry));
						printf("catalog: %s\n", entry.name);
					}
#endif
				}
				else
				{
					fprintf(stderr, "%s: 0x%02x: unknown header type\n",filename, header.magic[0]);
				}

				break;
			}

			n = sizeof(PH) + ntohl(header.textsize) + ntohl(header.datasize) + ntohl(header.relocsize) + ntohl(header.symbolsize);
			n += ntohs(header.commentsize) + ntohs(header.namesize) + ntohs(header.rcssize);
			inputs[inputcount].content = (char *)malloc(n);
			if (inputs[inputcount].content == NULL)
			{
				fprintf(stderr, "addinputmodules: malloc(%d) fail\n", n);
				exit(-2);
			}
			memcpy(inputs[inputcount].content, &header, sizeof(header));
			read(fd, inputs[inputcount].content + sizeof(PH), n - sizeof(PH));

			/* worth only loading symbols and relocs? */
			inputs[inputcount].relocs = inputs[inputcount].content + sizeof(PH) + ntohl(header.textsize) + ntohl(header.datasize);
			inputs[inputcount].symbols = inputs[inputcount].relocs + ntohl(header.relocsize);

			/* track usage stats */
			inputs[inputcount].used = 0;
			
			/* do we have a name for this unit? */
			strcpy(unitname, basename(filename));
			if (ntohs(header.namesize))
			{
				char modname[32];

				namelen = ntohs(header.namesize);
				memcpy(modname, inputs[inputcount].content + n - namelen, namelen);
				modname[namelen] = '\0';

				if (strcmp(unitname, modname))
				{
					/* append submod name */
					strcat(unitname, "::");
					strcat(unitname, modname);
				}
			}
			strcpy(inputs[inputcount].srcfile, unitname);

			/* cache hashed symbols */
			inputs[inputcount].relochashes = hash_reloc_names(inputcount);
			inputs[inputcount].symbolhashes = hash_symbol_names(inputcount);

			if (verbose==3) fprintf(stderr, "added text:%8.8x data:%8.8lx %s\n", ntohl(header.textsize), ntohl(header.datasize), inputs[inputcount].srcfile);
			inputcount++;
			if (inputcount >= MAXINPUTS)
			{
				fprintf(stderr, "too many inputs\n");
				exit(2);
			}
		}
		close(fd);
	}

	return fd;
}

int findworkingset()
{
  externalsymbol *rootsymbol;
  int i,j,culled;
  unsigned short mask;
  
	rootsymbol = symbolfind(makehash(ENTRYPOINT,ENTRYPOINTLEN));
	if (rootsymbol)
	{
		set depends;
		
		memset(&depends, 0, sizeof(depends));
		gatherdependence(&depends, rootsymbol->srcunit, 0);

#ifdef USE_BITFIELD
		for(i=0; i<MAXINPUTS/16; i++)
		{
			if (depends.members[i])
			{
				mask = 1;
				for (j=0; j<16; j++)
				{
					if (depends.members[i] & mask)
						inputs[(i<<4) + j].used++;
					mask <<= 1;
				}
			}
		}
#else
		for(i=0; i<depends.lastentry; i++)
		{
			inputs[depends.members[i]].used++;
		}
#endif
	}
	else
	{
		fprintf(stderr, "can't find '%s' entrypoint\n",ENTRYPOINT);
		return -1;
	}
	if (verbose==2) fprintf(stderr, "found %d compile units\n", inputcount);
	
	/* now we can cull unreferenced compileunits */
	culled = 0;
	for(i=0; i<inputcount; i++)
	{
		/* is it never referenced? */
		if (inputs[i].used == 0)
		{
			/* these can be NULL if no relocs or symbols */
			if (inputs[i].relochashes) free(inputs[i].relochashes);
			if (inputs[i].symbolhashes) free(inputs[i].symbolhashes);
			free(inputs[i].content);
			inputs[i].content = NULL;
			
			if (verbose == 2) fprintf(stderr, "%s: unreferenced\n",inputs[i].srcfile);
			culled++;
		}
	}

	if (verbose) fprintf(stderr,"culled %d compile units (%d remain)\n", culled, inputcount);
	return 0;
}

void round_and_concat_sections(ph, out_fd)
PH *ph;
int out_fd;
{
  int i;

	/* concat text sections and assign final offsets */
	ph->textstart = htonl(TEXTBASE);
	for(i=0; i<inputcount; i++)
	{
		PH *header = (PH *)inputs[i].content;
		int rounding;

		/* has it been culled? */
		if (!header)
			continue;
			
		/* this text section offset in new file text section */
		inputs[i].textoff = ntohl(ph->textsize);
		
		rounding = ((ntohl(header->textsize) + 3) & -4) - ntohl(header->textsize);
		inputs[i].rounded_textsize = ntohl(header->textsize) + rounding;

		/* advance to make space for section */
		lseek(out_fd, inputs[i].rounded_textsize, SEEK_CUR);
	
		/* update total text segment size */
		ph->textsize = htonl(ntohl(ph->textsize) + inputs[i].rounded_textsize);
	}
	
	/* concat data sections (and bss) */
	ph->datastart = htonl(ntohl(ph->textsize));
	if (justcat == 0)
	{
		/* enforce 4k boundary */
		ph->datastart = htonl((ntohl(ph->datastart) + (PAGESZ-1)) & -PAGESZ);
	}
 
	for(i=0; i<inputcount; i++)
	{
		PH *header = (PH *)inputs[i].content;
		int rounding;

		/* has it been culled? */
		if (!header)
			continue;
			
		/* this data section offset in new file data section */
		inputs[i].dataoff = ntohl(ph->datasize);
	
		rounding = ((ntohl(header->datasize) + 3) & -4) - ntohl(header->datasize);
		inputs[i].rounded_datasize = ntohl(header->datasize) + rounding;
		
		/* advance to make space for section */
		lseek(out_fd, inputs[i].rounded_datasize, SEEK_CUR);

		/* update total data segment size */
		ph->datasize = htonl(ntohl(ph->datasize) + inputs[i].rounded_datasize);
	}

	/* concat bss sections */
	for(i=0; i<inputcount; i++)
	{
		PH *header = (PH *)inputs[i].content;
		int rounding;

		/* has it been culled? */
		if (!header)
			continue;
			
		/* this bss section offset in new file bss section */
		inputs[i].bssoff = ntohl(ph->bsssize);
	
		rounding = ((ntohl(header->bsssize) + 3) & -4) - ntohl(header->bsssize);
		inputs[i].rounded_bsssize = ntohl(header->bsssize) + rounding;
		
		/* update total data segment size */
		ph->bsssize = htonl(ntohl(ph->bsssize) + inputs[i].rounded_bsssize);
	}
}

int rebase_and_resolve(missing, ph, out_fd, textstart, datastart, bssstart)
missingset *missing;
PH *ph;
int out_fd, textstart, datastart, bssstart;
{
	int i,n = 0;
  register compileunit *input = inputs;
  
	for(i=0; i<inputcount; i++, input++)
	{
		unsigned int *hptr;
		char *rd,*endrd;
		PH *header = (PH *)input->content;

		/* has it been culled? */
		if (!header)
			continue;
			
		/* update every reloc record */
		hptr = input->relochashes;
		rd = input->relocs;
		endrd = rd + ntohl(header->relocsize);
		while(rd < endrd)
		{
			relocheader rr;
			short kind;
			int* addend;
			int addendoffset = 0;

			/* aligned for m68k */
			memcpy(&rr, rd, sizeof(rr));

			kind = ntohs(rr.kind);
			/* referencing which segment? */
			switch(kind & 0xf0)
			{
				case 0x00:
					addendoffset = 0;
					break;
				case 0x40:
					addendoffset = textstart + input->textoff;
					break;
				case 0x80:
					addendoffset = datastart + input->dataoff;
					break;
				case 0xc0:
					addendoffset = bssstart + input->bssoff;
					break;
			}

			if (justcat == 0)
			{
				/* resolve external to internal */
				if (kind & 0x8000)
				{
					/* lookup final offset */
					externalsymbol *es = symbolfind(*hptr);
					if (es)
					{
						if (verbose==2) fprintf(stderr, "%20s: resolved symbol for %s with symbol in %s@0x%08.8x\n", (rd + sizeof(rr)), input->srcfile, inputs[es->srcunit].srcfile, es->finaloffset);
						addendoffset = es->finaloffset;
					}
					else
					if (addmissing(missing, (rd+sizeof(rr)), (int)ntohs(rr.len)))
					{
						fprintf(stderr, "%32s: missing symbol for %s\n", (rd + sizeof(rr)), input->srcfile);
					}
				}
			}

			/* relocation for which segment; NB addend is relative to in-file sections not in-memory address */
			addend = NULL;
			switch(kind & 0xf)
			{
				/* TEXT */
				case 1:
					addend = (int *)(input->content + sizeof(PH) + ntohl(rr.offset));
					rr.offset = htonl(ntohl(rr.offset) + input->textoff);
					break;
					
				/* DATA */
				case 2:
					addend = (int *)(inputs[i].content + sizeof(PH) + ntohl(header->textsize) + ntohl(rr.offset));
					rr.offset = htonl(ntohl(rr.offset) + input->dataoff);
					break;

				default:
					fprintf(stderr, "unknown kind %d\n", kind & 0xf);
					break;
			}

			/* aligned for m68k, so copy back updated offset */
			if (justcat)
				memcpy(rd, &rr, sizeof(rr));

			/* apply addend */
			if (addend)
					*addend = htonl(ntohl(*addend) + addendoffset);

			rd += sizeof(relocheader);
			rd += ntohs(rr.len);
			hptr++;
			
			/* counting records */
			n++;
		}

		/* keep reloc record */
		if (justcat)
		{
			write(out_fd, input->relocs, ntohl(header->relocsize));
			ph->relocsize = htonl(ntohl(ph->relocsize) + ntohl(header->relocsize));
		}
	}
 
  return n;
}

int export_symbols(ph, out_fd, textstart, datastart, bssstart)
PH *ph;
int out_fd, textstart, datastart, bssstart;
{
  int i,j,n,len;
  
  n = len = 0;
  symbolclear();
  if (justcat == 0)
    len += symbolemit(out_fd, "$$syscall", 9, SEGABS, 0x00004e4f);

  /* 3 passes to write out in TEXT,DATA,BSS order */
#ifdef SORT_BY_SEGMENT
  for(j=SEGTEXT; j<=SEGBSS; j++)
  {
    /* ensure we emit at the right pass */
    if (justcat == 0)
    {
      if (j == SEGTEXT)
        len += symbolemit(out_fd, "ETEXT", 5, SEGTEXT, ntohl(ph->textstart) + ntohl(ph->textsize));
      if (j == SEGDATA)
        len += symbolemit(out_fd, "EDATA", 5, SEGDATA, ntohl(ph->datastart) + ntohl(ph->datasize));
      if (j == SEGBSS)
        len += symbolemit(out_fd, "END", 3, SEGBSS, bssstart + ntohl(ph->bsssize));
    }
#else
	{
    if (justcat == 0)
    {
			len += symbolemit(out_fd, "ETEXT", 5, SEGTEXT, ntohl(ph->textstart) + ntohl(ph->textsize));
			len += symbolemit(out_fd, "EDATA", 5, SEGDATA, ntohl(ph->datastart) + ntohl(ph->datasize));
			len += symbolemit(out_fd, "END", 3, SEGBSS, bssstart + ntohl(ph->bsssize));
		}
#endif
		for(i=0; i<inputcount; i++)
		{
			unsigned int *hptr;
			char *sdata,*endsd;
			PH *header = (PH *)inputs[i].content;

			/* has it been culled? */
			if (!header)
				continue;
				
			hptr = inputs[i].symbolhashes;
      sdata = inputs[i].symbols;
      endsd = sdata + ntohl(header->symbolsize);
      while(sdata < endsd)
      {
        symbolheader sym;
        char *name;
        
        /* aligned for m68k */
        memcpy(&sym, sdata, sizeof(sym));
        name = sdata+sizeof(sym);
        
        /* filter to just what we're looking for */
#ifdef SORT_BY_SEGMENT
        if (ntohs(sym.segment) == j)
#endif
        {
          if (justcat == 0)
          {
            if (ntohs(sym.kind) & 0x8000)
            {
              fprintf(stderr, "error, should not be any external symbols\n");
            }
          }
       
          switch(ntohs(sym.segment))
          {
            case SEGTEXT:
              sym.offset = htonl(textstart + ntohl(sym.offset) + inputs[i].textoff);
              break;
            case SEGDATA:
              sym.offset = htonl(datastart + ntohl(sym.offset) + inputs[i].dataoff);
              break;
            case SEGBSS:
              sym.offset = htonl(bssstart + ntohl(sym.offset) + inputs[i].bssoff);
              break;
          }
      
          /* only if we have not seen it before */
          if (!symboladd(i, *hptr, ntohs(sym.segment), ntohl(sym.offset)))
          {
            n++;

            write(out_fd, &sym, sizeof(symbolheader));
            len += sizeof(symbolheader);
            if (sym.len)
            {
              write(out_fd, name, ntohs(sym.len));
              len += ntohs(sym.len);
            }
          }
        }
  
        sdata += sizeof(symbolheader);
        sdata += ntohs(sym.len);
        hptr++;
      }
    }
  }
  /* update header */
  ph->symbolsize = htonl(len);

  return n;
}

void finalize_offsets(out_fd, textstart, datastart, bssstart)
int out_fd;
int textstart,datastart,bssstart;
{
	int i;
	
	symbolclear();
	for(i=0; i<inputcount; i++)
	{
		unsigned int *hptr;
		char *sdata,*endsd;
		PH *header = (PH *)inputs[i].content;

		/* has it been culled? */
		if (!header)
			continue;

		hptr = inputs[i].symbolhashes;
		sdata = inputs[i].symbols;
		endsd = sdata + ntohl(header->symbolsize);
		while(sdata < endsd)
		{
			symbolheader sym;
			int finaloffset;
			
			/* aligned for m68k */
			memcpy(&sym, sdata, sizeof(sym));

			/* NB finaloffset relative to section starts */
			finaloffset = 0;
			switch(ntohs(sym.segment))
			{
				case SEGTEXT:
					finaloffset = textstart + (ntohl(sym.offset) + inputs[i].textoff);
					break;
				case SEGDATA:
					finaloffset = datastart + (ntohl(sym.offset) + inputs[i].dataoff);
					break;
				case SEGBSS:
					finaloffset = bssstart + (ntohl(sym.offset) + inputs[i].bssoff);
					break;
			}
			
			symboladd(i, *hptr, ntohs(sym.segment), finaloffset);
   
		  sdata += sizeof(symbolheader);
		  sdata += ntohs(sym.len);
		  hptr++;
		}
	}
}

int main(argc, argv)
int argc;
char **argv;
{
char outputname[256];
char libpath[128];
short libargs[32];
int libcount;
int fd, out_fd;
int n,j,i = 0;
int textstart;
int datastart;
int bssstart;
int showmap;
PH ph;
off_t crp;
externalsymbol *rootsymbol;
missingset missing;

	/* cmd line args */
	cmdline[0] = '\0';
	inputcount = 0;
	libcount = 0;
	out_fd = -1;

	/* defaults */
	strcpy(outputname, "output");
	showmap = 0;

	for(i=1; i<argc; i++)
	{
		if (argv[i][0] == '-' || argv[i][0] == '+')
		{
			if (argv[i][1] == '?')
			{
        printf("ld +map [+reloc] [+strip] [+verbose] +o=<filename> files +l<libname>\n");
				printf("Concatenates relocatable object files (.r) into a single file\n");
				printf("Symbols and relocation records are rebased.\n");
				printf("In addition, for a full link, aload also performs:\n");
				printf("Dependencies are followed from symbol 'Start' to determine\nwhat objects are needed.\n");
				printf("External symbols are resolved to absolute addresses\n");
				exit(0);
			}
			else
			if (argv[i][1] == 'p')
				reportperf = 1;
			else
			if (argv[i][1] == 'r')
				justcat = 1;
			else
			if (argv[i][1] == 'm')
				showmap = 1;
			else
			if (argv[i][1] == 's')
				stripsymbols = 1;
			else
			if (argv[i][1] == 'v')
			{
				verbose = 1;
				if (argv[i][2] == 'v')
					verbose = 2;
			}
			else
			if (argv[i][1] == 'o' && argv[i][2] == '=')
			{
				strncpy(outputname, (argv[i]+3), sizeof(outputname));
			}
			else
			if (argv[i][1] == 'T' && argv[i][2] == '=')
			{
          /* TEXT base */
      }
			else
			if (argv[i][1] == 'D' && argv[i][2] == '=')
			{
          /* DATA base */
      }
			else
			if (argv[i][1] == 'l' && argv[i][2] == '=')
			{
				libargs[libcount++] = i;
			}
		}
		else
    {
      /* linking needs Start stub */
      if (justcat == 0)
      {
        if (inputcount == 0)
          addinputmodules(CRTFILE);
      }
      
      if (addinputmodules(argv[i]) < 0)
      {
        fprintf(stderr, "%s: not found\n", argv[i]);
      }
    }
	}
	if (verbose) fprintf(stderr, "processing %d compile units.\n", inputcount);
	if (inputcount == 0)
		exit(0);

	/* add specified libs */
	for(i=0; i<libcount; i++)
	{
		char *libname = argv[libargs[i]]+3;
		/* <cwd> */
		sprintf(libpath, "./%s", libname);
		if (addinputmodules(argv[i]+3) < 0)
		{
			/* <cwd>/lib */
			sprintf(libpath, "lib/%s", libname);
			if (addinputmodules(libpath) < 0)
			{
				/* system lib dir */
				sprintf(libpath, "%s/%s", LIBPATH, libname);
				if (addinputmodules(libpath) < 0)
				{
					fprintf(stderr, "%s: failed to find library\n", libname);
					exit(-1);
				}
			}
		}
	}
	/* add standard libs */
	sprintf(libpath, "%s/%s", LIBPATH, "clibs");
	addinputmodules(libpath);
	sprintf(libpath, "%s/%s", LIBPATH, "cmathlib");
	addinputmodules(libpath);

	/* one off initialization */
	missing.lastentry = 0;
	buckets[0].symbols = NULL;
	totaltime =
	starttime = time(NULL);
	/* gather all symbols so we can see what is actually referenced */
	symbolclear();
	for(i=0; i<inputcount; i++)
	{
		int result;
		unsigned int *hptr;
		char *sdata,*endsd;
		PH *header = (PH *)inputs[i].content;
    
		/* has it been culled? */
		if (!header)
			continue;
		
		hptr = inputs[i].symbolhashes;
    sdata = inputs[i].symbols;
    endsd = sdata + ntohl(header->symbolsize);
    while(sdata < endsd)
    {
      symbolheader sym;

      /* aligned for m68k */
      memcpy(&sym, sdata, sizeof(sym));

      /* we dont care about finaloffsets, just gathering all symbols */
      result = symboladd(i, *hptr, ntohs(sym.segment), 0);
      if (result)
      {
        fprintf(stderr, "%.*s: duplicate symbol in %s (originally %s)\n", ntohs(sym.len), (char *)(sdata+sizeof(sym)), inputs[i].srcfile, inputs[-result-1].srcfile);
      }

      /* tek-cc gets this expression wrong as a combined add.. */
      sdata += sizeof(symbolheader);
      sdata += ntohs(sym.len);
      hptr++;
    }
	}
	timing("gather symbols: %d\n");

	/* adding predefined loader symbols */
	symboladd(0, makehash("$$syscall", 9), SEGABS, 0);
	symboladd(0, makehash("ETEXT", 5), SEGTEXT, 0);
	symboladd(0, makehash("EDATA", 5), SEGDATA, 0);
	symboladd(0, makehash("END", 3), SEGBSS, 0);
	if (verbose) fprintf(stderr, "found %d unique symbols\n", symbolcount());
	
	if (justcat == 0)
	{
		starttime = time(NULL);

    /* if we are performing full link, then walk dependencies to determine working set */
    findworkingset();
    
    timing("workset: %d\n");
    
	}
	if (verbose) fprintf(stderr, "linking %d compile units\n", inputcount);

	/* create output file */
	if (outputname[0])
	{
			out_fd = creat(outputname, S_IREAD | S_IWRITE);
			if (out_fd < 0)
			{
				fprintf(stderr, "%s: output file failed: %s\n", outputname, strerror(errno));
				return 0;
			}
			/* need to explicitly set execute bits */
			chmod(outputname, S_IREAD | S_IWRITE | S_IEXEC | S_IOREAD | S_IOEXEC );
	}


	/* setup header type based on if this a simple concat or a full link */
	memset(&ph, 0, sizeof(ph));
	ph.magic[0] = justcat ? 0x05 : 0x04;
	ph.source = htons(2);
	ph.configuration = htons(4);
	ph.rcssize = htons(rcslog());
	ph.namesize = htons(strlen(basename(outputname)));
	if (justcat == 0)
	{
		/* keep invoking commandline */
		ph.commentsize = htons(comment(argc, argv));
	}
	write(out_fd, &ph, sizeof(ph));

	/* layout space for sections in output file */
	starttime = time(NULL);
  round_and_concat_sections(&ph, out_fd);
	timing("concat: %d\n");

	/* if this is a full link, we want addresses, not relative offsets */
	if (justcat == 0)
	{
		textstart = ntohl(ph.textstart);
		datastart = ntohl(ph.datastart);
		bssstart = ntohl(ph.datastart) + ntohl(ph.datasize);
		if (verbose==3) fprintf(stderr, "BROKEN Generating addresses %8.8x %8.8x %8.8x\n",textstart,datastart,bssstart);
	}
	else
	{
		/* relative offsets */
		textstart = datastart = bssstart = 0;
	}

	/* gather all symbols with final offsets */
	starttime = time(NULL);
	finalize_offsets(out_fd, textstart, datastart, bssstart);
	timing("finalize: %d\n");

	/* adding predefined loader symbols */
  /* this is an ABS symbol for trap#15 instruction used for kernel calls */
  /* The trap instruction is 16-bits so we shift this up to effect the hiword */
	symboladd(0, makehash("$$syscall", 9), SEGABS, 0x4e4f0000);
	symboladd(0, makehash("ETEXT", 5), SEGTEXT, ntohl(ph.textstart) + ntohl(ph.textsize));
	symboladd(0, makehash("EDATA", 5), SEGDATA, ntohl(ph.datastart) + ntohl(ph.datasize));
	symboladd(0, makehash("END", 3), SEGBSS, bssstart + ntohl(ph.bsssize));
	if (verbose) fprintf(stderr, "using %d unique symbols\n", symbolcount());

	/* if this is a full link, we want a xfer address */
	if (justcat == 0)
	{
		ph.flags = htons(0x8040);	/* valid xfer + xfer TEXT */
		ph.xferaddress = htonl(TEXTBASE);
		rootsymbol = symbolfind(ENTRYPOINT,ENTRYPOINTLEN);
		if (rootsymbol)
		{
			ph.xferaddress = htonl(rootsymbol->finaloffset);
		}
	}

	/* rebase reloc records and resolve external symbols */
	starttime = time(NULL);
  n = rebase_and_resolve(&missing, &ph, out_fd, textstart, datastart, bssstart);
	if (verbose) fprintf(stderr, "%d relocation records\n", n);
	timing("rebase & resolve: %d\n");

	/* export symbols if requested */
	starttime = time(NULL);
	n = 0;
	if (stripsymbols == 0)
    n = export_symbols(&ph, out_fd, textstart, datastart, bssstart);
	timing("export symbols: %d\n");
	
	if (verbose) fprintf(stderr, "exported %d symbols\n", n);

  /* inform incomplete link */
	if (missing.lastentry > 0)
  {
		fprintf(stderr, "*** %d missing symbols (unresolved)\n", missing.lastentry);
		for(i=0; i<missing.lastentry; i++)
		{
      /* need to map missing.members[i] to original string! */
		}
		
		/* invalidate output */
		ftruncate(out_fd, 0);
		close(out_fd);
		exit(-4);
  }

	/* comment section */
	write(out_fd, cmdline, ntohs(ph.commentsize));
	
	/* RCS section */
	write(out_fd, rcs, ntohs(ph.rcssize));
	
	/* name section */
	write(out_fd, basename(outputname), ntohs(ph.namesize));
	
	/* update header with final values */
	lseek(out_fd, 0, SEEK_SET);
	write(out_fd, &ph, sizeof(ph));

	/* write edited text (accounting for rounding) */
	for(i=0; i<inputcount; i++)
	{
		PH *header = (PH *)inputs[i].content;
		if (!header)
			continue;
		write(out_fd, inputs[i].content + sizeof(PH), inputs[i].rounded_textsize);
	}

	/* write edited data (accounting for rounding) */
	for(i=0; i<inputcount; i++)
	{
		PH *header = (PH *)inputs[i].content;
		if (!header)
			continue;
		write(out_fd, inputs[i].content + sizeof(PH) + ntohl(header->textsize), inputs[i].rounded_datasize);
	}

	close(out_fd);
	
	starttime = totaltime;
	timing("total time %d\n");
	
	if (verbose)
	{
		fprintf(stderr, "-----------------\n");
		fprintf(stderr, "Created file '%s'\n",outputname);
		fprintf(stderr, "textstart = %8.8x\n", ntohl(ph.textstart));
		fprintf(stderr, "textsize  = %8.8x\n", ntohl(ph.textsize));
		fprintf(stderr, "datastart = %8.8x\n", ntohl(ph.datastart));
		fprintf(stderr, "datasize  = %8.8x\n", ntohl(ph.datasize));
		fprintf(stderr, "bsssize   = %8.8x\n", ntohl(ph.bsssize));
		fprintf(stderr, "xferaddr  = %8.8x\n", ntohl(ph.xferaddress));
		fprintf(stderr, "relocsize = %8.8x\n", ntohl(ph.relocsize));
		fprintf(stderr, "symbolsize= %8.8x\n", ntohl(ph.symbolsize));
		fprintf(stderr, "rcssize   = %8.8x\n", ntohs(ph.rcssize));
		fprintf(stderr, "namesize  = %8.8x\n", ntohs(ph.namesize));
	}
  if (showmap)
  {
    fprintf(stderr, "\nModule Map\nTEXT       DATA       BSS        MODULE NAME\n");
    for(i=0; i<inputcount; i++)
    {
      PH *header = (PH *)inputs[i].content;
      fprintf(stderr, "0x%08.8x 0x%08.8x 0x%08.8x %s\n", ntohl(ph.textstart)+inputs[i].textoff, ntohl(ph.datastart)+inputs[i].dataoff, ntohl(ph.datastart)+ntohl(ph.datasize)+inputs[i].bssoff, inputs[i].srcfile);
    }
  }

  return 0;
}
