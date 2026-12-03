#include "mock_hw.h"
#include "../../bleuart/src/app_keyscan_map.c"   /* keyscan_map / keyscan_key_name 的唯一副本 */
/* 与 app_keyscan.h 的 keyscan_is_key_pressed 等价；本文件不包含板级头，
 * 以免把 mock_app.h 的静态桩拉进来造成重复定义。 */
static int pressed(const uint32_t hw[2], unsigned k)
{
    unsigned i;
    if (k == 0u || k >= 30u) return 0;
    for (i = 0; i < 2u; i++)
        if ((hw[i] & keyscan_map[k][i]) != keyscan_map[k][i]) return 0;
    return 1;
}
int main(void){unsigned i,j,k;uint32_t raw[2];
 assert(sizeof(keyscan_map)/sizeof(keyscan_map[0])==30u);
 assert(sizeof(keyscan_key_name)/sizeof(keyscan_key_name[0])==30u);
 for(i=1;i<30u;i++){
  raw[0]=keyscan_map[i][0];raw[1]=keyscan_map[i][1];
  assert((raw[0]|raw[1])!=0u);
  {uint32_t bits=raw[0]|raw[1];unsigned ones=0u;
   while(bits){ones+=(unsigned)(bits&1u);bits>>=1;}
   assert(ones==1u);}
  assert(keyscan_key_name[i]!=0 && keyscan_key_name[i][0]!='\0');
  for(k=1;k<30u;k++){
   if(k==i)assert(pressed(raw,k));
   else assert(!pressed(raw,k));
  }
 }
 raw[0]=keyscan_map[29][0];raw[1]=keyscan_map[29][1];
 assert(raw[0]==1u&&raw[1]==0u&&pressed(raw,29));
 for(i=1;i<29;i++)assert(!pressed(raw,(unsigned)i));
 for(i=1;i<30u;i++)
  for(j=i+1;j<30u;j++)
   assert(memcmp(keyscan_map[i],keyscan_map[j],sizeof(keyscan_map[i]))!=0);
 /* 组合键按包含关系判定：数字2 + 确定 仍各自独立 */
 raw[0]=0u;raw[1]=keyscan_map[20][1]|keyscan_map[3][1];
 assert(pressed(raw,20)&&pressed(raw,3));
 for(i=1;i<30u;i++)if(i!=20&&i!=3)assert(!pressed(raw,i));
 raw[0]=0u;raw[1]=0u;
 for(i=1;i<30u;i++)assert(!pressed(raw,i));
 puts("matrix: 30-entry table (K0+K1..K29), 29 unique single-bit positions, digit0 on word0, name table complete, per-key isolation and chord containment PASS");return 0;}