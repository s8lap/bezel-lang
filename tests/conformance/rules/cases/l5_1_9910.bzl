//! case: l5_1_9910
//! doc: stdlib
//! section: 5.1
//! title: Max and Min over a LinkedList, a Stack and a Set of a non-nullable Ord follow its CompareTo
//! rule: `Min` and `Max` without a selector are generic over comparable types:
//! cites: 5.1, 14.2
//! expect: run
//! stdout: 2 0 2 0 2 0
//! notes: Harvested from the #9537 review (r43-rev-m226-9537, probes q01, q04, q05, q07). The accepting
//!   twin of s14_2_9921 .. s14_2_9923: the same non-Array receivers over the non-nullable element type.
//!   Trace: values B=1, C=2, A=0 added; Max is C (2), Min is A (0), for each of the three receivers.
module Conf;

public enum Ord: IComparable<Ord>
  A, B, C;
  public method CompareTo(other: Ord): int =>
    (if int(this) < int(other) then -1 elif int(this) > int(other) then 1 else 0);
end Ord;

public class Program
  public static method Main(): int
    using var ll := new LinkedList<Ord>();
    ll.Add(Ord.B);
    ll.Add(Ord.C);
    ll.Add(Ord.A);
    using var st := new Stack<Ord>();
    st.Push(Ord.B);
    st.Push(Ord.C);
    st.Push(Ord.A);
    using var se := new Set<Ord>();
    se.Add(Ord.B);
    se.Add(Ord.C);
    se.Add(Ord.A);
    Console.WriteLine(int(ll.Max()).ToString() + " " + int(ll.Min()).ToString() + " " + int(st.Max()).ToString() + " "
      + int(st.Min()).ToString() + " " + int(se.Max()).ToString() + " " + int(se.Min()).ToString());
    return 0;
  end Main;
end Program;
