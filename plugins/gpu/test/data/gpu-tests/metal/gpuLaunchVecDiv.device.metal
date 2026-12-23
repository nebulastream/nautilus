#include <metal_stdlib>
using namespace metal;

kernel void vecDiv(
    device uchar* var_$1 [[buffer(0)]],
    device uchar* var_$2 [[buffer(1)]],
    device uchar* var_$3 [[buffer(2)]],
    uint3 nautilus_threadIdx [[thread_position_in_threadgroup]],
    uint3 nautilus_blockIdx [[threadgroup_position_in_grid]],
    uint3 nautilus_blockDim [[threads_per_threadgroup]],
    uint3 nautilus_gridDim [[threadgroups_per_grid]]
) {
uint var_$7;
ulong var_$8;
ulong var_$9;
ulong var_$10;
device uchar* var_$11;
ulong var_$12;
ulong var_$13;
ulong var_$14;
device uchar* var_$15;
uint var_$16;
uint var_$17;
uint var_$18;
bool var_$19;
uint var_$22;
ulong var_$23;
ulong var_$24;
ulong var_$25;
device uchar* var_$26;
int __pc = 0;
while (true) {
switch (__pc) {
case 0: {
var_$7 = nautilus_threadIdx.x;
var_$8 = (ulong)4;
var_$9 = (ulong)var_$7;
var_$10 = var_$9*var_$8;
var_$11 = var_$1+var_$10;
var_$12 = (ulong)4;
var_$13 = (ulong)var_$7;
var_$14 = var_$13*var_$12;
var_$15 = var_$2+var_$14;
var_$16 = *((device uint*)(var_$11));
var_$17 = *((device uint*)(var_$15));
var_$18 = (uint)0;
var_$19 = var_$17 == var_$18;
if (var_$19){
{
}
__pc = 1; continue;
}else{
{
}
__pc = 2; continue;}
}
case 1: {
{
}
__pc = 2; continue;
}
case 2: {
var_$22 = var_$16/var_$17;
var_$23 = (ulong)4;
var_$24 = (ulong)var_$7;
var_$25 = var_$24*var_$23;
var_$26 = var_$3+var_$25;
*((device uint*)(var_$26)) = var_$22;
return;
}
}
}
}

