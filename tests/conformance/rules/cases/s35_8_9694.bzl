//! case: s35_8_9694
//! doc: spec
//! section: 35.8
//! title: a choice implementing IComparable of itself satisfies the constraint with its public CompareTo
//! rule: providing matching public members per [§10.5](#sec-restrictions)'s enum model
//! cites: 35.8, 14.2, 11.2
//! expect: run
//! stdout: -1
//! issue: 9493
//! notes: Harvested from the #9493 review (r43-rev-c229-9794, probe v5_choice_icomparable, strengthened so the
//!   match is exercised through the constraint). Rank lists IComparable<Rank> and supplies the matching
//!   public CompareTo(other: Rank): int; 14.2 rule 7 then lets Rank satisfy `where T: IComparable<T>` and
//!   Cmp dispatches to the declared member. Low weighs 1 and High weighs 2, so Low.CompareTo(High) is 1 -
//!   2 = -1.
module Conf;

public choice Rank: IComparable<Rank>
  Low,
  High;

  public method CompareTo(other: Rank): int
    return Weight() - other.Weight();
  end CompareTo;

  private method Weight(): int => (case this of Low => 1, High => 2);
end Rank;

public class Program
  public static method Cmp<T>(a: T, b: T): int where T: IComparable<T>
    return a.CompareTo(b);
  end Cmp;

  public static method Main()
    Console.WriteLine(Cmp(Rank.Low, Rank.High));
  end Main;
end Program;
