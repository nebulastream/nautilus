; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: read)
define float @execute(ptr readonly %0, ptr readonly %1) local_unnamed_addr #0 {
  %3 = getelementptr i8, ptr %0, i64 8
  %4 = getelementptr i8, ptr %0, i64 16
  %5 = getelementptr i8, ptr %0, i64 24
  %6 = getelementptr i8, ptr %0, i64 32
  %7 = getelementptr i8, ptr %0, i64 40
  %8 = getelementptr i8, ptr %0, i64 48
  %9 = getelementptr i8, ptr %0, i64 56
  %10 = getelementptr i8, ptr %1, i64 8
  %11 = getelementptr i8, ptr %1, i64 16
  %12 = getelementptr i8, ptr %1, i64 24
  %13 = getelementptr i8, ptr %1, i64 32
  %14 = getelementptr i8, ptr %1, i64 40
  %15 = getelementptr i8, ptr %1, i64 48
  %16 = getelementptr i8, ptr %1, i64 56
  %17 = load <2 x float>, ptr %0, align 4
  %18 = load <2 x float>, ptr %3, align 4
  %19 = load <2 x float>, ptr %4, align 4
  %20 = load <2 x float>, ptr %5, align 4
  %21 = load <2 x float>, ptr %6, align 4
  %22 = load <2 x float>, ptr %7, align 4
  %23 = load <2 x float>, ptr %8, align 4
  %24 = load <2 x float>, ptr %9, align 4
  %25 = load <2 x float>, ptr %1, align 4
  %26 = load <2 x float>, ptr %10, align 4
  %27 = load <2 x float>, ptr %11, align 4
  %28 = load <2 x float>, ptr %12, align 4
  %29 = load <2 x float>, ptr %13, align 4
  %30 = load <2 x float>, ptr %14, align 4
  %31 = load <2 x float>, ptr %15, align 4
  %32 = load <2 x float>, ptr %16, align 4
  %33 = fmul <2 x float> %17, %25
  %34 = fmul <2 x float> %18, %26
  %35 = fmul <2 x float> %19, %27
  %36 = fmul <2 x float> %20, %28
  %37 = fmul <2 x float> %21, %29
  %38 = fmul <2 x float> %22, %30
  %39 = fmul <2 x float> %23, %31
  %40 = fmul <2 x float> %24, %32
  %41 = fadd <2 x float> %33, %37
  %42 = fadd <2 x float> %34, %38
  %43 = fadd <2 x float> %35, %39
  %44 = fadd <2 x float> %36, %40
  %45 = fadd <2 x float> %41, %43
  %46 = fadd <2 x float> %42, %44
  %47 = fadd <2 x float> %45, %46
  %shift = shufflevector <2 x float> %47, <2 x float> poison, <2 x i32> <i32 1, i32 poison>
  %foldExtExtBinop = fadd <2 x float> %47, %shift
  %48 = extractelement <2 x float> %foldExtExtBinop, i64 0
  ret float %48
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(argmem: read) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
