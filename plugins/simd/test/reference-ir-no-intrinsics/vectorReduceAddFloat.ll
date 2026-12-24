; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: read)
define float @execute(ptr readonly %0) local_unnamed_addr #0 {
  %2 = getelementptr i8, ptr %0, i64 8
  %3 = getelementptr i8, ptr %0, i64 16
  %4 = getelementptr i8, ptr %0, i64 24
  %5 = getelementptr i8, ptr %0, i64 32
  %6 = getelementptr i8, ptr %0, i64 40
  %7 = getelementptr i8, ptr %0, i64 48
  %8 = getelementptr i8, ptr %0, i64 56
  %9 = load <2 x float>, ptr %0, align 4
  %10 = load <2 x float>, ptr %2, align 4
  %11 = load <2 x float>, ptr %3, align 4
  %12 = load <2 x float>, ptr %4, align 4
  %13 = load <2 x float>, ptr %5, align 4
  %14 = load <2 x float>, ptr %6, align 4
  %15 = load <2 x float>, ptr %7, align 4
  %16 = load <2 x float>, ptr %8, align 4
  %17 = fadd <2 x float> %9, %13
  %18 = fadd <2 x float> %10, %14
  %19 = fadd <2 x float> %11, %15
  %20 = fadd <2 x float> %12, %16
  %21 = fadd <2 x float> %17, %19
  %22 = fadd <2 x float> %18, %20
  %23 = fadd <2 x float> %21, %22
  %shift = shufflevector <2 x float> %23, <2 x float> poison, <2 x i32> <i32 1, i32 poison>
  %foldExtExtBinop = fadd <2 x float> %23, %shift
  %24 = extractelement <2 x float> %foldExtExtBinop, i64 0
  ret float %24
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
