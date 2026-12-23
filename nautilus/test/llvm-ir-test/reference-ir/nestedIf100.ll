; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

; Function Attrs: mustprogress nofree norecurse nosync nounwind willreturn memory(none)
define signext i32 @execute(i32 %0) local_unnamed_addr #0 {
  %2 = icmp sgt i32 %0, 0
  br i1 %2, label %5, label %3

3:                                                ; preds = %152, %150, %149, %147, %146, %144, %143, %141, %140, %138, %137, %135, %134, %132, %131, %129, %128, %126, %125, %123, %122, %120, %119, %117, %116, %114, %113, %111, %110, %108, %107, %105, %104, %102, %101, %99, %98, %96, %95, %93, %92, %90, %89, %87, %86, %84, %83, %81, %80, %78, %77, %75, %74, %72, %71, %69, %68, %66, %65, %63, %62, %60, %59, %57, %56, %54, %53, %51, %50, %48, %47, %45, %44, %42, %41, %39, %38, %36, %35, %33, %32, %30, %29, %27, %26, %24, %23, %21, %20, %18, %17, %15, %14, %12, %11, %9, %8, %6, %5, %1
  %4 = phi i32 [ 0, %1 ], [ %spec.select, %152 ], [ 98, %150 ], [ 97, %149 ], [ 96, %147 ], [ 95, %146 ], [ 94, %144 ], [ 93, %143 ], [ 92, %141 ], [ 91, %140 ], [ 90, %138 ], [ 89, %137 ], [ 88, %135 ], [ 87, %134 ], [ 86, %132 ], [ 85, %131 ], [ 84, %129 ], [ 83, %128 ], [ 82, %126 ], [ 81, %125 ], [ 80, %123 ], [ 79, %122 ], [ 78, %120 ], [ 77, %119 ], [ 76, %117 ], [ 75, %116 ], [ 74, %114 ], [ 73, %113 ], [ 72, %111 ], [ 71, %110 ], [ 70, %108 ], [ 69, %107 ], [ 68, %105 ], [ 67, %104 ], [ 66, %102 ], [ 65, %101 ], [ 64, %99 ], [ 63, %98 ], [ 62, %96 ], [ 61, %95 ], [ 60, %93 ], [ 59, %92 ], [ 58, %90 ], [ 57, %89 ], [ 56, %87 ], [ 55, %86 ], [ 54, %84 ], [ 53, %83 ], [ 52, %81 ], [ 51, %80 ], [ 50, %78 ], [ 49, %77 ], [ 48, %75 ], [ 47, %74 ], [ 46, %72 ], [ 45, %71 ], [ 44, %69 ], [ 43, %68 ], [ 42, %66 ], [ 41, %65 ], [ 40, %63 ], [ 39, %62 ], [ 38, %60 ], [ 37, %59 ], [ 36, %57 ], [ 35, %56 ], [ 34, %54 ], [ 33, %53 ], [ 32, %51 ], [ 31, %50 ], [ 30, %48 ], [ 29, %47 ], [ 28, %45 ], [ 27, %44 ], [ 26, %42 ], [ 25, %41 ], [ 24, %39 ], [ 23, %38 ], [ 22, %36 ], [ 21, %35 ], [ 20, %33 ], [ 19, %32 ], [ 18, %30 ], [ 17, %29 ], [ 16, %27 ], [ 15, %26 ], [ 14, %24 ], [ 13, %23 ], [ 12, %21 ], [ 11, %20 ], [ 10, %18 ], [ 9, %17 ], [ 8, %15 ], [ 7, %14 ], [ 6, %12 ], [ 5, %11 ], [ 4, %9 ], [ 3, %8 ], [ 2, %6 ], [ 1, %5 ]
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
  br i1 %.not4, label %3, label %18

18:                                               ; preds = %17
  %19 = icmp samesign ugt i32 %0, 10
  br i1 %19, label %20, label %3

20:                                               ; preds = %18
  %.not5 = icmp eq i32 %0, 11
  br i1 %.not5, label %3, label %21

21:                                               ; preds = %20
  %22 = icmp samesign ugt i32 %0, 12
  br i1 %22, label %23, label %3

23:                                               ; preds = %21
  %.not6 = icmp eq i32 %0, 13
  br i1 %.not6, label %3, label %24

24:                                               ; preds = %23
  %25 = icmp samesign ugt i32 %0, 14
  br i1 %25, label %26, label %3

26:                                               ; preds = %24
  %.not7 = icmp eq i32 %0, 15
  br i1 %.not7, label %3, label %27

27:                                               ; preds = %26
  %28 = icmp samesign ugt i32 %0, 16
  br i1 %28, label %29, label %3

29:                                               ; preds = %27
  %.not8 = icmp eq i32 %0, 17
  br i1 %.not8, label %3, label %30

30:                                               ; preds = %29
  %31 = icmp samesign ugt i32 %0, 18
  br i1 %31, label %32, label %3

32:                                               ; preds = %30
  %.not9 = icmp eq i32 %0, 19
  br i1 %.not9, label %3, label %33

33:                                               ; preds = %32
  %34 = icmp samesign ugt i32 %0, 20
  br i1 %34, label %35, label %3

35:                                               ; preds = %33
  %.not10 = icmp eq i32 %0, 21
  br i1 %.not10, label %3, label %36

36:                                               ; preds = %35
  %37 = icmp samesign ugt i32 %0, 22
  br i1 %37, label %38, label %3

38:                                               ; preds = %36
  %.not11 = icmp eq i32 %0, 23
  br i1 %.not11, label %3, label %39

39:                                               ; preds = %38
  %40 = icmp samesign ugt i32 %0, 24
  br i1 %40, label %41, label %3

41:                                               ; preds = %39
  %.not12 = icmp eq i32 %0, 25
  br i1 %.not12, label %3, label %42

42:                                               ; preds = %41
  %43 = icmp samesign ugt i32 %0, 26
  br i1 %43, label %44, label %3

44:                                               ; preds = %42
  %.not13 = icmp eq i32 %0, 27
  br i1 %.not13, label %3, label %45

45:                                               ; preds = %44
  %46 = icmp samesign ugt i32 %0, 28
  br i1 %46, label %47, label %3

47:                                               ; preds = %45
  %.not14 = icmp eq i32 %0, 29
  br i1 %.not14, label %3, label %48

48:                                               ; preds = %47
  %49 = icmp samesign ugt i32 %0, 30
  br i1 %49, label %50, label %3

50:                                               ; preds = %48
  %.not15 = icmp eq i32 %0, 31
  br i1 %.not15, label %3, label %51

51:                                               ; preds = %50
  %52 = icmp samesign ugt i32 %0, 32
  br i1 %52, label %53, label %3

53:                                               ; preds = %51
  %.not16 = icmp eq i32 %0, 33
  br i1 %.not16, label %3, label %54

54:                                               ; preds = %53
  %55 = icmp samesign ugt i32 %0, 34
  br i1 %55, label %56, label %3

56:                                               ; preds = %54
  %.not17 = icmp eq i32 %0, 35
  br i1 %.not17, label %3, label %57

57:                                               ; preds = %56
  %58 = icmp samesign ugt i32 %0, 36
  br i1 %58, label %59, label %3

59:                                               ; preds = %57
  %.not18 = icmp eq i32 %0, 37
  br i1 %.not18, label %3, label %60

60:                                               ; preds = %59
  %61 = icmp samesign ugt i32 %0, 38
  br i1 %61, label %62, label %3

62:                                               ; preds = %60
  %.not19 = icmp eq i32 %0, 39
  br i1 %.not19, label %3, label %63

63:                                               ; preds = %62
  %64 = icmp samesign ugt i32 %0, 40
  br i1 %64, label %65, label %3

65:                                               ; preds = %63
  %.not20 = icmp eq i32 %0, 41
  br i1 %.not20, label %3, label %66

66:                                               ; preds = %65
  %67 = icmp samesign ugt i32 %0, 42
  br i1 %67, label %68, label %3

68:                                               ; preds = %66
  %.not21 = icmp eq i32 %0, 43
  br i1 %.not21, label %3, label %69

69:                                               ; preds = %68
  %70 = icmp samesign ugt i32 %0, 44
  br i1 %70, label %71, label %3

71:                                               ; preds = %69
  %.not22 = icmp eq i32 %0, 45
  br i1 %.not22, label %3, label %72

72:                                               ; preds = %71
  %73 = icmp samesign ugt i32 %0, 46
  br i1 %73, label %74, label %3

74:                                               ; preds = %72
  %.not23 = icmp eq i32 %0, 47
  br i1 %.not23, label %3, label %75

75:                                               ; preds = %74
  %76 = icmp samesign ugt i32 %0, 48
  br i1 %76, label %77, label %3

77:                                               ; preds = %75
  %.not24 = icmp eq i32 %0, 49
  br i1 %.not24, label %3, label %78

78:                                               ; preds = %77
  %79 = icmp samesign ugt i32 %0, 50
  br i1 %79, label %80, label %3

80:                                               ; preds = %78
  %.not25 = icmp eq i32 %0, 51
  br i1 %.not25, label %3, label %81

81:                                               ; preds = %80
  %82 = icmp samesign ugt i32 %0, 52
  br i1 %82, label %83, label %3

83:                                               ; preds = %81
  %.not26 = icmp eq i32 %0, 53
  br i1 %.not26, label %3, label %84

84:                                               ; preds = %83
  %85 = icmp samesign ugt i32 %0, 54
  br i1 %85, label %86, label %3

86:                                               ; preds = %84
  %.not27 = icmp eq i32 %0, 55
  br i1 %.not27, label %3, label %87

87:                                               ; preds = %86
  %88 = icmp samesign ugt i32 %0, 56
  br i1 %88, label %89, label %3

89:                                               ; preds = %87
  %.not28 = icmp eq i32 %0, 57
  br i1 %.not28, label %3, label %90

90:                                               ; preds = %89
  %91 = icmp samesign ugt i32 %0, 58
  br i1 %91, label %92, label %3

92:                                               ; preds = %90
  %.not29 = icmp eq i32 %0, 59
  br i1 %.not29, label %3, label %93

93:                                               ; preds = %92
  %94 = icmp samesign ugt i32 %0, 60
  br i1 %94, label %95, label %3

95:                                               ; preds = %93
  %.not30 = icmp eq i32 %0, 61
  br i1 %.not30, label %3, label %96

96:                                               ; preds = %95
  %97 = icmp samesign ugt i32 %0, 62
  br i1 %97, label %98, label %3

98:                                               ; preds = %96
  %.not31 = icmp eq i32 %0, 63
  br i1 %.not31, label %3, label %99

99:                                               ; preds = %98
  %100 = icmp samesign ugt i32 %0, 64
  br i1 %100, label %101, label %3

101:                                              ; preds = %99
  %.not32 = icmp eq i32 %0, 65
  br i1 %.not32, label %3, label %102

102:                                              ; preds = %101
  %103 = icmp samesign ugt i32 %0, 66
  br i1 %103, label %104, label %3

104:                                              ; preds = %102
  %.not33 = icmp eq i32 %0, 67
  br i1 %.not33, label %3, label %105

105:                                              ; preds = %104
  %106 = icmp samesign ugt i32 %0, 68
  br i1 %106, label %107, label %3

107:                                              ; preds = %105
  %.not34 = icmp eq i32 %0, 69
  br i1 %.not34, label %3, label %108

108:                                              ; preds = %107
  %109 = icmp samesign ugt i32 %0, 70
  br i1 %109, label %110, label %3

110:                                              ; preds = %108
  %.not35 = icmp eq i32 %0, 71
  br i1 %.not35, label %3, label %111

111:                                              ; preds = %110
  %112 = icmp samesign ugt i32 %0, 72
  br i1 %112, label %113, label %3

113:                                              ; preds = %111
  %.not36 = icmp eq i32 %0, 73
  br i1 %.not36, label %3, label %114

114:                                              ; preds = %113
  %115 = icmp samesign ugt i32 %0, 74
  br i1 %115, label %116, label %3

116:                                              ; preds = %114
  %.not37 = icmp eq i32 %0, 75
  br i1 %.not37, label %3, label %117

117:                                              ; preds = %116
  %118 = icmp samesign ugt i32 %0, 76
  br i1 %118, label %119, label %3

119:                                              ; preds = %117
  %.not38 = icmp eq i32 %0, 77
  br i1 %.not38, label %3, label %120

120:                                              ; preds = %119
  %121 = icmp samesign ugt i32 %0, 78
  br i1 %121, label %122, label %3

122:                                              ; preds = %120
  %.not39 = icmp eq i32 %0, 79
  br i1 %.not39, label %3, label %123

123:                                              ; preds = %122
  %124 = icmp samesign ugt i32 %0, 80
  br i1 %124, label %125, label %3

125:                                              ; preds = %123
  %.not40 = icmp eq i32 %0, 81
  br i1 %.not40, label %3, label %126

126:                                              ; preds = %125
  %127 = icmp samesign ugt i32 %0, 82
  br i1 %127, label %128, label %3

128:                                              ; preds = %126
  %.not41 = icmp eq i32 %0, 83
  br i1 %.not41, label %3, label %129

129:                                              ; preds = %128
  %130 = icmp samesign ugt i32 %0, 84
  br i1 %130, label %131, label %3

131:                                              ; preds = %129
  %.not42 = icmp eq i32 %0, 85
  br i1 %.not42, label %3, label %132

132:                                              ; preds = %131
  %133 = icmp samesign ugt i32 %0, 86
  br i1 %133, label %134, label %3

134:                                              ; preds = %132
  %.not43 = icmp eq i32 %0, 87
  br i1 %.not43, label %3, label %135

135:                                              ; preds = %134
  %136 = icmp samesign ugt i32 %0, 88
  br i1 %136, label %137, label %3

137:                                              ; preds = %135
  %.not44 = icmp eq i32 %0, 89
  br i1 %.not44, label %3, label %138

138:                                              ; preds = %137
  %139 = icmp samesign ugt i32 %0, 90
  br i1 %139, label %140, label %3

140:                                              ; preds = %138
  %.not45 = icmp eq i32 %0, 91
  br i1 %.not45, label %3, label %141

141:                                              ; preds = %140
  %142 = icmp samesign ugt i32 %0, 92
  br i1 %142, label %143, label %3

143:                                              ; preds = %141
  %.not46 = icmp eq i32 %0, 93
  br i1 %.not46, label %3, label %144

144:                                              ; preds = %143
  %145 = icmp samesign ugt i32 %0, 94
  br i1 %145, label %146, label %3

146:                                              ; preds = %144
  %.not47 = icmp eq i32 %0, 95
  br i1 %.not47, label %3, label %147

147:                                              ; preds = %146
  %148 = icmp samesign ugt i32 %0, 96
  br i1 %148, label %149, label %3

149:                                              ; preds = %147
  %.not48 = icmp eq i32 %0, 97
  br i1 %.not48, label %3, label %150

150:                                              ; preds = %149
  %151 = icmp samesign ugt i32 %0, 98
  br i1 %151, label %152, label %3

152:                                              ; preds = %150
  %.not49 = icmp eq i32 %0, 99
  %spec.select = select i1 %.not49, i32 99, i32 100
  br label %3
}

attributes #0 = { mustprogress nofree norecurse nosync nounwind willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
