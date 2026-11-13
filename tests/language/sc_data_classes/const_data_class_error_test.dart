// Splart (SP-004): errors for `data class const`. They are the language's own
// const-constructor and const-collection errors, at the user's tokens; a
// primary constructor parameter that isn't a `final` field is an
// expected-`final` error at that parameter.
// SharedOptions=--enable-experiment=sc-data-classes

data class const NotFinalBodyField(final int x) {
//         ^^^^^
// [analyzer] COMPILE_TIME_ERROR.CONST_CONSTRUCTOR_WITH_NON_FINAL_FIELD
//                                ^
// [cfe] Constructor is marked 'const' so all fields must be final.
  int counter = 0;
}

data class const NotFinalParameter(final int x, var int y);
//         ^^^^^
// [analyzer] COMPILE_TIME_ERROR.CONST_CONSTRUCTOR_WITH_NON_FINAL_FIELD
//                                ^
// [cfe] Constructor is marked 'const' so all fields must be final.
//                                              ^^^
// [analyzer] SYNTACTIC_ERROR.EXPECTED_TOKEN
// [cfe] Expected 'final' before this.

data class NotFinal(final int x, int y);
//                               ^^^
// [analyzer] SYNTACTIC_ERROR.EXPECTED_TOKEN
// [cfe] Expected 'final' before this.

class NotConstBase {
  NotConstBase();
}

data class const NotConstSuper(final int x) extends NotConstBase;
//         ^^^^^
// [analyzer] COMPILE_TIME_ERROR.CONST_CONSTRUCTOR_WITH_NON_CONST_SUPER
//                            ^
// [cfe] A constant constructor can't call a non-constant super constructor.

data class const D(final int x);

data class NotConst(final int x);

void main() {
  const D(1);
  int n = 1;
  const D(n);
//        ^
// [analyzer] COMPILE_TIME_ERROR.CONST_WITH_NON_CONSTANT_ARGUMENT
// [cfe] Not a constant expression.
  // A data class has its own ==, so it can't be a const set element or map key.
  const set = {D(1)};
//            ^
// [cfe] Constant evaluation error:
//             ^^^^
// [analyzer] COMPILE_TIME_ERROR.CONST_SET_ELEMENT_NOT_PRIMITIVE_EQUALITY
  const map = {D(1): 'one'};
//            ^
// [cfe] Constant evaluation error:
//             ^^^^
// [analyzer] COMPILE_TIME_ERROR.CONST_MAP_KEY_NOT_PRIMITIVE_EQUALITY
  const NotConst(1);
//^^^^^
// [analyzer] COMPILE_TIME_ERROR.CONST_WITH_NON_CONST
//      ^
// [cfe] Cannot invoke a non-'const' constructor where a const expression is expected.
  print([n, set, map, NotFinal(1, 2), NotFinalBodyField(1), NotFinalParameter(1, 2), NotConstSuper(1)]);
}
