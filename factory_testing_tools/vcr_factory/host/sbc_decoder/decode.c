/* VCR factory audio transport: SBC 16 kHz, mono, 16 blocks, 8 subbands,
 * bitpool 30, 68 bytes/frame. The decoder itself is unmodified libsbc 1.3. */
#include <stdio.h>
#include <stdint.h>
#include <wchar.h>
#include <io.h>
#include <fcntl.h>
#include <string.h>
#include "libsbc/sbc.h"

static int wave_header(FILE *out, uint32_t bytes) {
    unsigned char header[44] = {
        'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',
        16,0,0,0,1,0,1,0,0x80,0x3e,0,0,0x00,0x7d,0,0,
        2,0,16,0,'d','a','t','a',0,0,0,0
    };
    uint32_t size = bytes + 36;
    for(int i=0;i<4;i++) {
        header[4+i]=(unsigned char)(size>>(8*i));
        header[40+i]=(unsigned char)(bytes>>(8*i));
    }
    return fwrite(header,1,sizeof header,out)==sizeof header;
}

static int decode(FILE *in, FILE *out, int wav) {
    sbc_t sbc;
    unsigned char frame[68], pcm[256];
    uint32_t bytes=0;
    int ok=0;
    if(sbc_init(&sbc,0)!=0) return 0;
    sbc.endian=SBC_LE;
    if(wav && !wave_header(out,0)) goto done;
    for(;;) {
        size_t n=fread(frame,1,sizeof frame,in),written=0;
        if(n==0 && feof(in)) break;
        if(n!=sizeof frame || frame[0]!=0x9c || frame[1]!=0x31 || frame[2]!=0x1e) {
            fprintf(stderr,"Invalid or truncated VCR SBC frame\n");goto done;
        }
        if(sbc_decode(&sbc,frame,sizeof frame,pcm,sizeof pcm,&written)!=sizeof frame || written!=sizeof pcm) {
            fprintf(stderr,"SBC frame decode/CRC failure\n");goto done;
        }
        if(bytes>UINT32_MAX-36-sizeof pcm || fwrite(pcm,1,written,out)!=written) goto done;
        bytes+=(uint32_t)written;
        if(!wav && fflush(out)!=0) goto done;
    }
    if(ferror(in) || bytes==0) goto done;
    if(wav && (fseek(out,0,SEEK_SET)!=0 || !wave_header(out,bytes))) goto done;
    ok=fflush(out)==0;
done:
    sbc_finish(&sbc);
    return ok;
}

int wmain(int argc, wchar_t **argv) {
    if(argc==2 && wcscmp(argv[1],L"--pcm")==0) {
        _setmode(_fileno(stdin),_O_BINARY);
        _setmode(_fileno(stdout),_O_BINARY);
        return decode(stdin,stdout,0)?0:1;
    }
    if(argc==4 && wcscmp(argv[1],L"--wav")==0) {
        FILE *in=NULL,*out=NULL;
        int ok;
        if(_wfopen_s(&in,argv[2],L"rb")!=0) return 1;
        if(_wfopen_s(&out,argv[3],L"wb")!=0) {fclose(in);return 1;}
        ok=decode(in,out,1);
        fclose(in);
        if(fclose(out)!=0) ok=0;
        if(!ok) _wremove(argv[3]);
        return ok?0:1;
    }
    fprintf(stderr,"Usage: VCRSbcDecode --wav input.sbc output.wav | --pcm\n");
    return 2;
}
