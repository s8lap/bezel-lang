//! case: s22_3_9422
//! doc: spec
//! section: 22.3
//! title: a lambda that passes `out` to a captured owned Array local is rejected
//! rule: no location of **owned state** — an owned local or `owned` parameter, an `owned` field, an
//!   owning-collection or owning-inline-array slot
//! cites: 28.3, 27.5
//! expect: reject
//! diagnostic: owned
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe r03_arr_owned). a is an owned
//!   Array<int> local; FillA(out a) would replace it. Section 22.3 bars an owned local as a
//!   ref/out argument. The base admitted the lambda form because the captured binding was not
//!   read as owned state; the verdict is the same inside a lambda (28.3 Captured owned bindings
//!   also makes assignment to a captured owned binding a compile error). The accepting twin is
//!   s28_3_9404 (an `out var` declared inside the lambda). Green on staging (fix #9877).
module Conf;
public class Program
  public static method FillA(out a: Array<int>)
    a := new Array<int>(2);
  end FillA;
  public static method Main(): int
    var a := new Array<int>(3);
    var f := lambda() => do FillA(out a); end;
    f();
    return 0;
  end Main;
end Program;
