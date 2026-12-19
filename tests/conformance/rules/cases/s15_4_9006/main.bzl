//! case: s15_4_9006
//! doc: spec
//! section: 15.4
//! title: an imported generic's Set<T> parameter admits a collection literal
//! rule: `Set<T>` and `OwningSet<T>` (sets).
//! cites: 14.5, 2.8.2
//! expect: run
//! output: 7
//! issue: 10831
//! notes: Harvested from rev-m125; two modules. The generic twin of s15_4_9004: T is bound to int by
//!   the second argument, the literal [1] is checked against Set<int>, and the call returns 7. A known
//!   divergence at the time of harvest: the imported channel refuses it with the codegen-side text "a
//!   collection literal cannot target the imported parameter type here" (#10831).
module App;
import Lib;

public class Program
  public static method Main()
    Console.WriteLine(L9006.S([1], 2));
  end Main;
end Program;
