; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: nofree norecurse nosync nounwind memory(none)
define signext i32 @execute(i32 %0) local_unnamed_addr #0 {
  %.not2 = icmp eq i32 %0, 0
  br i1 %.not2, label %._crit_edge, label %.lr.ph.preheader

.lr.ph.preheader:                                 ; preds = %1
  %min.iters.check = icmp ult i32 %0, 8
  br i1 %min.iters.check, label %.lr.ph.preheader7, label %vector.ph

vector.ph:                                        ; preds = %.lr.ph.preheader
  %n.vec = and i32 %0, -8
  br label %vector.body

vector.body:                                      ; preds = %vector.body, %vector.ph
  %index = phi i32 [ 0, %vector.ph ], [ %index.next, %vector.body ]
  %vec.phi = phi <4 x i32> [ zeroinitializer, %vector.ph ], [ %12, %vector.body ]
  %vec.phi6 = phi <4 x i32> [ zeroinitializer, %vector.ph ], [ %13, %vector.body ]
  %vec.ind = phi <4 x i32> [ <i32 0, i32 1, i32 2, i32 3>, %vector.ph ], [ %vec.ind.next, %vector.body ]
  %step.add = add <4 x i32> %vec.ind, splat (i32 4)
  %2 = icmp sgt <4 x i32> %vec.ind, splat (i32 5)
  %3 = icmp sgt <4 x i32> %step.add, splat (i32 5)
  %4 = zext <4 x i1> %2 to <4 x i32>
  %5 = zext <4 x i1> %3 to <4 x i32>
  %6 = select <4 x i1> %2, <4 x i32> splat (i32 22), <4 x i32> splat (i32 20)
  %7 = select <4 x i1> %3, <4 x i32> splat (i32 22), <4 x i32> splat (i32 20)
  %8 = add <4 x i32> %vec.phi, splat (i32 10)
  %9 = add <4 x i32> %vec.phi6, splat (i32 10)
  %10 = add <4 x i32> %8, %4
  %11 = add <4 x i32> %9, %5
  %12 = add <4 x i32> %10, %6
  %13 = add <4 x i32> %11, %7
  %index.next = add nuw i32 %index, 8
  %vec.ind.next = add <4 x i32> %vec.ind, splat (i32 8)
  %14 = icmp eq i32 %index.next, %n.vec
  br i1 %14, label %middle.block, label %vector.body, !llvm.loop !1

middle.block:                                     ; preds = %vector.body
  %bin.rdx = add <4 x i32> %13, %12
  %15 = tail call i32 @llvm.vector.reduce.add.v4i32(<4 x i32> %bin.rdx)
  %cmp.n = icmp eq i32 %0, %n.vec
  br i1 %cmp.n, label %._crit_edge, label %.lr.ph.preheader7

.lr.ph.preheader7:                                ; preds = %.lr.ph.preheader, %middle.block
  %.ph = phi i32 [ 0, %.lr.ph.preheader ], [ %15, %middle.block ]
  %.ph8 = phi i32 [ 0, %.lr.ph.preheader ], [ %n.vec, %middle.block ]
  br label %.lr.ph

.lr.ph:                                           ; preds = %.lr.ph.preheader7, %.lr.ph
  %16 = phi i32 [ %21, %.lr.ph ], [ %.ph, %.lr.ph.preheader7 ]
  %17 = phi i32 [ %22, %.lr.ph ], [ %.ph8, %.lr.ph.preheader7 ]
  %18 = icmp sgt i32 %17, 5
  %19 = zext i1 %18 to i32
  %.v = select i1 %18, i32 22, i32 20
  %spec.select = add i32 %16, 10
  %20 = add i32 %spec.select, %19
  %21 = add i32 %20, %.v
  %22 = add nuw i32 %17, 1
  %.not = icmp eq i32 %22, %0
  br i1 %.not, label %._crit_edge, label %.lr.ph, !llvm.loop !4

._crit_edge:                                      ; preds = %.lr.ph, %middle.block, %1
  %.lcssa = phi i32 [ 0, %1 ], [ %15, %middle.block ], [ %21, %.lr.ph ]
  ret i32 %.lcssa
}

; Function Attrs: nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare i32 @llvm.vector.reduce.add.v4i32(<4 x i32>) #1

attributes #0 = { nofree norecurse nosync nounwind memory(none) }
attributes #1 = { nocallback nofree nosync nounwind speculatable willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = distinct !{!1, !2, !3}
!2 = !{!"llvm.loop.isvectorized", i32 1}
!3 = !{!"llvm.loop.unroll.runtime.disable"}
!4 = distinct !{!4, !3, !2}
