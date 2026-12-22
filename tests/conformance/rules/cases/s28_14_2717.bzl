//! case: s28_14_2717
//! doc: spec
//! section: 28.14
//! title: an implementation that spells its return unmarked meets the interface declaration's bound
//! rule: The bound is read … at the declaration a member implements or overrides as well as at its own
//! cites: 28.14, 11.2, 28.3.5
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
//! notes: Until #9435 lands, a compiler may reject on the 11.2 return mismatch instead.
module Conf;

import System.Collections;

public interface IWatch
  method Watch(scoped h: () -> ()): owned IEnumerable<int>;
end IWatch;

public class W: IWatch
  private scoped _h: (() -> ())?;
  public method Watch(scoped h: () -> ()): IEnumerable<int>
    _h := h;
    yield return 1;
  end Watch;
end W;
