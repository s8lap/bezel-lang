//! case: s14_5_9510
//! doc: spec
//! section: 14.5
//! title: a method bound naming the class parameter is read under the
//!   receiver instantiation (rejected)
//! rule: constraint satisfaction is checked after inference completes, on the
//!   full substitution, exactly as for a written type-argument list
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: constraint
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_11) review
//!   (corpus-candidates).
module Conf;
// trace: h2 is a Holder<Other>, so Mk<K> requires `K: IBox<Other>`. The target Num2? binds K = Num2, which
//   implements IBox<Num2> only: rejected at the call.

public interface IBox<T> end IBox;
public class Num2: IBox<Num2> public constructor() end constructor; end Num2;
public class Other: IBox<Num2> public constructor() end constructor; end Other;
public class Holder<E>
  public method Mk<K>(): owned K? where K: IBox<E>
    return null;
  end Mk;
end Holder;

public class Program
  public static method Main()
    var h2 := new Holder<Other>();
    var bad: Num2? := h2.Mk();
    Console.WriteLine(bad = null);
  end Main;
end Program;
