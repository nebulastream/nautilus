; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(none)
define signext i32 @execute(i32 %0) local_unnamed_addr #0 {
common.ret:
  %1 = icmp sgt i32 %0, 0
  %2 = zext i1 %1 to i32
  %.inv = icmp slt i32 %0, 2
  %spec.select = select i1 %.inv, i32 %2, i32 2
  %3 = insertelement <8 x i32> poison, i32 %0, i64 0
  %4 = shufflevector <8 x i32> %3, <8 x i32> poison, <8 x i32> zeroinitializer
  %5 = icmp sgt <8 x i32> %4, <i32 3, i32 2, i32 4, i32 5, i32 6, i32 7, i32 8, i32 9>
  %6 = bitcast <8 x i1> %5 to i8
  %7 = tail call i8 @llvm.ctpop.i8(i8 %6)
  %8 = zext nneg i8 %7 to i32
  %op.rdx = add nuw nsw i32 %spec.select, %8
  ret i32 %op.rdx
}

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare i8 @llvm.ctpop.i8(i8) #1

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(none) }
attributes #1 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
