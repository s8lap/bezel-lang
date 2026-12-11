//! case: s12_10_9602
//! doc: spec
//! section: 12.10
//! title: interfaces IA: IB and IB: IA are an inheritance cycle even when members are used
//! rule: A type may not, directly or transitively, list itself among its base types
//! cites: 12.10, 11.2
//! expect: reject
//! diagnostic: circular inheritance
//! notes: Harvested from rev-m111 (s12_10_mutual_nongeneric_interfaces_member_use_reject). Reject:
//!   the cycle is the single error ground.
module Conf;
// trace: IA extends IB and IB extends IA: a cycle of extended-interface edges, so each lists
//   itself among its base types transitively: a compile error. The member calls Get and Put are
//   legal were the cycle absent; the Nope call was dropped.
public interface IA: IB  method Get(): int;  end IA;
public interface IB: IA  method Put(): int;  end IB;
public class Prog
  public static method Use(a: IA): int
    return a.Get() + a.Put();
  end Use;
  public static method Main()
    Console.WriteLine(1);
  end Main;
end Prog;
