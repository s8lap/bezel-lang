//! case: s12_1_0081
//! doc: spec
//! section: 12.1
//! title: a widened by-value override does not become the witness of a differently named by-ref member
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 11.2, 22.6
//! expect: run
//! output: subw-m
//!   vbase-n
//!   done
//! notes: Harvested from rev-m36 (#10705): the by-ref boundary; M is widened and overridden, N(ref) is
//!   only declared by the base.
module Conf;

public interface IW
  method M(x: long);
  method N(ref y: long);
end IW;

public class VBase
  public virtual method M(x: long) Console.WriteLine("vbase-m"); end M;
  public virtual method N(ref y: long) Console.WriteLine("vbase-n"); end N;
end VBase;

public class SubW: VBase, IW
  public override method M(x: long?) Console.WriteLine("subw-m"); end M;
end SubW;

public class Program
  public static method Main(): int
    var i: IW := new SubW();
    var n: long := 7;
    i.M(5);
    i.N(ref n);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
