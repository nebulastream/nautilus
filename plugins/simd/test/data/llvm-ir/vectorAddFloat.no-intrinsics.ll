; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite)
define void @execute(ptr readonly %0, ptr readonly %1, ptr writeonly %2) local_unnamed_addr #0 {
  %4 = getelementptr i8, ptr %0, i64 16
  %5 = getelementptr i8, ptr %0, i64 32
  %6 = getelementptr i8, ptr %0, i64 48
  %7 = getelementptr i8, ptr %1, i64 16
  %8 = getelementptr i8, ptr %1, i64 32
  %9 = getelementptr i8, ptr %1, i64 48
  %10 = load <4 x float>, ptr %0, align 4
  %11 = load <4 x float>, ptr %1, align 4
  %12 = fadd <4 x float> %10, %11
  %13 = getelementptr i8, ptr %2, i64 16
  %14 = load <4 x float>, ptr %4, align 4
  %15 = load <4 x float>, ptr %7, align 4
  %16 = fadd <4 x float> %14, %15
  %17 = getelementptr i8, ptr %2, i64 32
  %18 = load <4 x float>, ptr %5, align 4
  %19 = load <4 x float>, ptr %8, align 4
  %20 = fadd <4 x float> %18, %19
  %21 = getelementptr i8, ptr %2, i64 48
  %22 = load <4 x float>, ptr %6, align 4
  %23 = load <4 x float>, ptr %9, align 4
  %24 = fadd <4 x float> %22, %23
  store <4 x float> %12, ptr %2, align 4
  store <4 x float> %16, ptr %13, align 4
  store <4 x float> %20, ptr %17, align 4
  store <4 x float> %24, ptr %21, align 4
  ret void
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
