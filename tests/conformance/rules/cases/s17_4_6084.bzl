//! case: s17_4_6084
//! doc: spec
//! section: 17.4
//! title: an as-cast to a choice yields a nullable choice that the null test reads
//! rule: When
//!   the target type is a value type, `x as T` produces `T?`: the boxed
//!   `Object`-or-interface input is unboxed to the value type if compatible,
//!   and the result is `null` otherwise. So `someObj as int` has type `int?`.
//!   The result type of `as` is always nullable, independent of whether the
//!   target is a value or reference type.
//! cites: 17.4, 12.7
//! expect: run
//! stdout: aschoice ok
//! issue: 6084
//! notes: The
//!   issue's own program (#6084): `oc as Ch` followed by the null test `<>
//!   null` used to fail LLVM IR verification (an icmp between an i32 and an
//!   i8 has-value flag), so the program did not compile at all. The result
//!   type of `as` is always nullable (the sentence above), so the null test
//!   over the choice's nullable result is now ordinary.

module Conf;

public choice Ch
  One(n: int),
  Two;
end Ch;

public class Program
  public static method Main(): int
    var oc: Object := Ch.One(3);
    var c2 := oc as Ch;
    if c2 <> null then Console.WriteLine("aschoice ok"); end if;
    return 0;
  end Main;
end Program;
