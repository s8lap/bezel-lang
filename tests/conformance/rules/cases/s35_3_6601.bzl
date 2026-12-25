//! case: s35_3_6601
//! doc: spec
//! section: 35.3
//! title: null constructs a nullable payload whose type mentions the body's type parameter
//! rule: Construction is qualified, resolving exactly as enum
//!   constants do ([§10.1](#sec-basic-syntax)):
//!   `FetchOutcome.NotModified` for a payload-free case (a value
//!   expression, not a call), `FetchOutcome.Failed(504, "upstream
//!   timeout")` for a payload case
//! cites: 35.3, 14.1, 7.1
//! expect: run
//! stdout: q
//! issue: 11170
module Conf;
// trace: HN<string>.A(null) constructs the payload case with a null of the payload's nullable type; the arm binds it, the null comparison is true, and the body's own x ("q") is printed.

public choice HN<T>
  A(X: T?),
  None;
end HN;

public class F
  public static method Mk<U>(x: U): string
    var c := HN<string>.A(null);
    return (case c of A(a) => (if a = null then $"{x}" else "z"), None => "n");
  end Mk;
end F;

public class Program
  public static method Main()
    Console.WriteLine(F.Mk<string>("q"));
  end Main;
end Program;
