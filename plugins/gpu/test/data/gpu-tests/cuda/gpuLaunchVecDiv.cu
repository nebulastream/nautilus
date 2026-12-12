
#include <cstdint>
#include <cuda_runtime.h>

__global__ void vecDiv(uint8_t* var_$1 ,uint8_t* var_$2 ,uint8_t* var_$3 ){
uint32_t var_$7;
uint64_t var_$8;
uint64_t var_$9;
uint64_t var_$10;
uint8_t* var_$11;
uint64_t var_$12;
uint64_t var_$13;
uint64_t var_$14;
uint8_t* var_$15;
uint32_t var_$16;
uint32_t var_$17;
uint32_t var_$18;
bool var_$19;
uint32_t var_$22;
uint64_t var_$23;
uint64_t var_$24;
uint64_t var_$25;
uint8_t* var_$26;
Block_0:
var_$7 = threadIdx.x;
var_$8 = (uint64_t)4;
var_$9 = (uint64_t)var_$7;
var_$10 = var_$9*var_$8;
var_$11 = var_$1+var_$10;
var_$12 = (uint64_t)4;
var_$13 = (uint64_t)var_$7;
var_$14 = var_$13*var_$12;
var_$15 = var_$2+var_$14;
var_$16 = *((uint32_t*)(var_$11));
var_$17 = *((uint32_t*)(var_$15));
var_$18 = (uint32_t)0;
var_$19 = var_$17 == var_$18;
if (var_$19){
{
}
goto Block_1;
}else{
{
}
goto Block_3;}

Block_1:
__builtin_trap();
{
}
goto Block_3;

Block_3:
var_$22 = var_$16/var_$17;
var_$23 = (uint64_t)4;
var_$24 = (uint64_t)var_$7;
var_$25 = var_$24*var_$23;
var_$26 = var_$3+var_$25;
*((uint32_t*)(var_$26)) = var_$22;
return;

}

extern "C" void execute(uint8_t* var_$1 ,uint8_t* var_$2 ,uint8_t* var_$3 ){
uint32_t var_$4;
uint32_t var_$6;
uint32_t var_$7;
uint32_t var_$8;
uint32_t var_$10;
uint32_t var_$11;
Block_0:
var_$4 = (uint32_t)1;
var_$6 = (uint32_t)1;
var_$7 = (uint32_t)1;
var_$8 = (uint32_t)256;
var_$10 = (uint32_t)1;
var_$11 = (uint32_t)1;
vecDiv<<<dim3(var_$4,var_$6,var_$7),dim3(var_$8,var_$10,var_$11)>>>(var_$1,var_$2,var_$3);
cudaDeviceSynchronize();
return;

}
