//! case: s17_4_6085
//! doc: spec
//! section: 17.4
//! title: an as-cast to an enum yields a nullable enum that the null test reads
//! rule: When
//!   the target type is a value type, `x as T` produces `T?`: the boxed
//!   `Object`-or-interface input is unboxed to the value type if compatible,
//!   and the result is `null` otherwise. So `someObj as int` has type `int?`.
//!   The result type of `as` is always nullable, independent of whether the
//!   target is a value or reference type.
//! cites: 17.4, 12.7
//! expect: run
//! stdout: asenum ok
//! issue: 6084
//! notes: The
//!   other type of #6084's family: the same null test over an enum target
//!   (the issue named the record and the int targets as working already, and
//!   the choice as the one that failed IR verification). The result type of
//!   `as` is always nullable (the sentence above), so the null test over the
//!   enum's nullable result is ordinary.

module Conf;

public enum E
  One,
  Two;
end E;

public class Program
  public static method Main(): int
    var oe: Object := E.One;
    var e2 := oe as E;
    if e2 <> null then Console.WriteLine("asenum ok"); end if;
    return 0;
  end Main;
end Program;
