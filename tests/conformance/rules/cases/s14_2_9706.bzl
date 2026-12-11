//! case: s14_2_9706
//! doc: spec
//! section: 14.2
//! title: a primitive, string and a user class are admitted at their own IComparable instantiation
//! rule: A primitive conforms to the interfaces its standard-library declaration lists ... that lists I
//!   (or any interface extending I) in its inheritance clause, that inherits from a class which
//!   conforms to I
//! cites: 14.2
//! expect: run
//! output: 9
//!   y
//!   3
//! notes: Harvested from rev-m115 (s14_2_cand_10472_d; #10472, fixed on r30-c1 by 6c0c68ef3, issue still
//!   open until the push). Admitting twin of s14_2_9703..9705.
module Conf;
// trace: int conforms to IComparable<int> by rule 5, string by its stdlib declaration (also rule 5), K by rule 1 (it lists IComparable<K>), so C<K>, C<string> and every Mx instantiation are admitted. Max<int>(5, 9) = 9; Max over strings follows ordinal comparison, so "y" > "x" gives y (stdlib 9.6); Max<long>(3, 1) = 3. Lines: 9, y, 3.
public class K: IComparable<K>
  public method CompareTo(o: K): int
    return 0;
  end CompareTo;
end K;
public class C<T> where T: IComparable<T>
end C;
public class W
  public static method Mx<T>(a: T, b: T): T where T: IComparable<T>
    return Math.Max<T>(a, b);
  end Mx;
end W;
public class Program
  public static method Main(): int
    var c: C<K>? := null;
    var d: C<string>? := null;
    Console.WriteLine(W.Mx<int>(5, 9));
    Console.WriteLine(W.Mx("x", "y"));
    Console.WriteLine(W.Mx<long>(3L, 1L));
    return 0;
  end Main;
end Program;
