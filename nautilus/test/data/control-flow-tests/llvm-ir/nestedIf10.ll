; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(none)
define signext i32 @execute(i32 %0) local_unnamed_addr #0 {
  %2 = icmp sgt i32 %0, 0
  br i1 %2, label %5, label %3

3:                                                ; preds = %17, %15, %14, %12, %11, %9, %8, %6, %5, %1
  %4 = phi i32 [ 0, %1 ], [ %spec.select, %17 ], [ 8, %15 ], [ 7, %14 ], [ 6, %12 ], [ 5, %11 ], [ 4, %9 ], [ 3, %8 ], [ 2, %6 ], [ 1, %5 ]
  ret i32 %4

5:                                                ; preds = %1
  %.not = icmp eq i32 %0, 1
  br i1 %.not, label %3, label %6

6:                                                ; preds = %5
  %7 = icmp samesign ugt i32 %0, 2
  br i1 %7, label %8, label %3

8:                                                ; preds = %6
  %.not1 = icmp eq i32 %0, 3
  br i1 %.not1, label %3, label %9

9:                                                ; preds = %8
  %10 = icmp samesign ugt i32 %0, 4
  br i1 %10, label %11, label %3

11:                                               ; preds = %9
  %.not2 = icmp eq i32 %0, 5
  br i1 %.not2, label %3, label %12

12:                                               ; preds = %11
  %13 = icmp samesign ugt i32 %0, 6
  br i1 %13, label %14, label %3

14:                                               ; preds = %12
  %.not3 = icmp eq i32 %0, 7
  br i1 %.not3, label %3, label %15

15:                                               ; preds = %14
  %16 = icmp samesign ugt i32 %0, 8
  br i1 %16, label %17, label %3

17:                                               ; preds = %15
  %.not4 = icmp eq i32 %0, 9
  %spec.select = select i1 %.not4, i32 9, i32 10
  br label %3
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
