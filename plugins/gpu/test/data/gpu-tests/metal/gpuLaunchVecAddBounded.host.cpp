#include <cstdint>
#include <cstring>
#include <Metal/Metal.h>

#define NAUTILUS_BUFFER_SIZE 4096

extern "C" void execute(uint8_t* var_$1 ,uint8_t* var_$2 ,uint8_t* var_$3 ,uint32_t var_$4 ){
uint32_t var_$5;
uint32_t var_$6;
uint32_t var_$7;
uint32_t var_$8;
bool var_$9;
uint32_t var_$12;
uint32_t var_$15;
uint32_t var_$16;
uint32_t var_$17;
uint32_t var_$19;
uint32_t var_$20;
Block_0:
var_$5 = (uint32_t)255;
var_$6 = var_$4+var_$5;
var_$7 = (uint32_t)256;
var_$8 = (uint32_t)0;
var_$9 = var_$7 == var_$8;
if (var_$9){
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
var_$12 = var_$6/var_$7;
var_$15 = (uint32_t)1;
var_$16 = (uint32_t)1;
var_$17 = (uint32_t)256;
var_$19 = (uint32_t)1;
var_$20 = (uint32_t)1;
// Metal kernel dispatch: vecAddBounded
{
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    NSError* error = nil;
    NSURL* libURL = [NSURL fileURLWithPath:@"__METALLIB_PATH__"];
    id<MTLLibrary> library = [device newLibraryWithURL:libURL error:&error];
    id<MTLFunction> kernelFunc = [library newFunctionWithName:@"vecAddBounded"];
    id<MTLComputePipelineState> pipeline = [device newComputePipelineStateWithFunction:kernelFunc error:&error];
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> cmdBuf = [queue commandBuffer];
    id<MTLComputeCommandEncoder> encoder = [cmdBuf computeCommandEncoder];
    [encoder setComputePipelineState:pipeline];
    id<MTLBuffer> buf_0 = [device newBufferWithBytes:(void*)var_$1 length:NAUTILUS_BUFFER_SIZE options:MTLResourceStorageModeShared];
    [encoder setBuffer:buf_0 offset:0 atIndex:0];
    id<MTLBuffer> buf_1 = [device newBufferWithBytes:(void*)var_$2 length:NAUTILUS_BUFFER_SIZE options:MTLResourceStorageModeShared];
    [encoder setBuffer:buf_1 offset:0 atIndex:1];
    id<MTLBuffer> buf_2 = [device newBufferWithBytes:(void*)var_$3 length:NAUTILUS_BUFFER_SIZE options:MTLResourceStorageModeShared];
    [encoder setBuffer:buf_2 offset:0 atIndex:2];
    [encoder setBytes:&var_$4 length:sizeof(uint32_t) atIndex:3];
    MTLSize grid = MTLSizeMake(var_$12,var_$15,var_$16);
    MTLSize block = MTLSizeMake(var_$17,var_$19,var_$20);
    [encoder dispatchThreadgroups:grid threadsPerThreadgroup:block];
    [encoder endEncoding];
    [cmdBuf commit];
    [cmdBuf waitUntilCompleted];
    memcpy((void*)var_$1, [buf_0 contents], NAUTILUS_BUFFER_SIZE);
    memcpy((void*)var_$2, [buf_1 contents], NAUTILUS_BUFFER_SIZE);
    memcpy((void*)var_$3, [buf_2 contents], NAUTILUS_BUFFER_SIZE);
}
return;

}
