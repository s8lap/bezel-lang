//! case: s14_5_9511
//! doc: spec
//! section: 14.5
//! title: the receiver-instantiation bound admits a conforming target-bound K
//! rule: A type parameter still unbound is bound from the call's **target
//!   type**, where the call site has one
//! cites: 14.5, 14.2
//! expect: run
//! stdout: True
//! issue: 8680
//! notes: Harvested from the rev-m72 (cand_8680_12) review
//!   (corpus-candidates).
module Conf;
// trace: h is a Holder<Num2>, so Mk<K> requires `K: IBox<Num2>`; both Num2 and Other implement IBox<Num2>, so
//   both target-bound calls are admitted. Mk returns null; r = null prints True.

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
    var h := new Holder<Num2>();
    var r: Num2? := h.Mk();
    var o: Other? := h.Mk();
    Console.WriteLine(r = null);
  end Main;
end Program;
