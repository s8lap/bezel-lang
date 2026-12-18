//! case: s12_1_0080
//! doc: spec
//! section: 12.1
//! title: a widened override of one parameter of a multi-parameter member is the interface witness
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 11.2
//! expect: run
//! output: subw
//!   done
//! notes: Harvested from rev-m36 (#10705): the widening at the first of two parameters.
module Conf;

public interface IW
  method M(x: long, y: long);
end IW;

public class VBase
  public virtual method M(x: long, y: long) Console.WriteLine("base"); end M;
end VBase;

public class SubW: VBase, IW
  public override method M(x: long?, y: long) Console.WriteLine("subw"); end M;
end SubW;

public class Program
  public static method Main(): int
    var i: IW := new SubW();
    i.M(5, 6);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
