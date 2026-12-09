//! case: s14_2_8902
//! doc: spec
//! section: 14.2
//! title: a nested record and a nested enum listing an interface satisfy an
//!   interface bound
//! rule: **T is a record** that lists I (or any interface extending I) in
//!   its inheritance clause and declares matching members
//! cites: 14.2, 10.5, 9.6, 11.6
//! expect: run
//! output: 4
//!   2
//!   6
//! issue: 10440
//! notes: Harvested from the rev-m17 review (corpus-candidates,
//!   nested_record_enum_conform). Admitting control for the nested-type
//!   conformance walk added by the fixes of #10434 and #10440 (on r30-c1):
//!   a nested type that conforms must still be admitted. Rewritten from the
//!   reviewer's fixture: a positional record replaces the body-constructor
//!   form, the choice (not named in section 11.6's list of nested kinds) is
//!   dropped, and conformance is observed through an interface bound.
module Conf;
// trace: Each nested type lists IShape and declares public Area(): int, so by the quoted clause (records) and clause 4 (enums) it conforms and satisfies where T: IShape. Use(new Outer.R(4)) = 4, Use(Outer.E.A) = 2, Use(new Outer.Mid.R2(5)) = 5 + 1 = 6.

public interface IShape
  method Area(): int;
end IShape;

public class Outer
  public record R(X: int): IShape
    public method Area(): int => X;
  end R;
  public enum E: IShape
    A, B;
    public method Area(): int => 2;
  end E;
  public class Mid
    public record R2(Y: int): IShape
      public method Area(): int => Y + 1;
    end R2;
  end Mid;
end Outer;

public class Program
  public static method Use<T>(x: T): int where T: IShape
    return x.Area();
  end Use;
  public static method Main()
    Console.WriteLine(Use(new Outer.R(4)).ToString());
    Console.WriteLine(Use(Outer.E.A).ToString());
    Console.WriteLine(Use(new Outer.Mid.R2(5)).ToString());
  end Main;
end Program;
