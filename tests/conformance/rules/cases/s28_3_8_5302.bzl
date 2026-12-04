//! case: s28_3_8_5302
//! doc: spec
//! section: 28.3.8
//! title: a returned closure that captures a plain Channel parameter is rejected
//! rule: a method's function-typed return is capture-free under the sink rule
//! cites: 28.3.4
//! expect: reject
//! diagnostic: returned closure captures
//! issue: 10206
//! notes: The parameter `c` is a plain borrow; a method's function-typed return is
//!   capture-free under the sink rule. Accepted on the base, rejected on the
//!   tip.
module M;
import System;
import System.Threading;
public class C
  public static method Clo(c: Channel<int>): () -> int
    return lambda() => c.Count;
  end Clo;
  public static method Main(): int
    return 0;
  end Main;
end C;
