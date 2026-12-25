//! case: s30_5_7016
//! doc: spec
//! section: 30.5
//! title: the explicit discard is an owned-consuming context for an IMPORTED `OwningTask<T>` await
//! rule: The explicit discard `_ := await t;` is not such a case: the discard is
//!   itself an owned-consuming position (this section's list; §17.13) and disposes
//!   the result.
//! cites: 30.5, 17.13, 2.8.2
//! expect: accept
//! issue: 11443
//! notes: Harvested from the #11443 review's corpus-candidates
//!   (s30_5_11443_imported_owning_task_discard). The discard position of the
//!   Pattern B await, at the imported spelling.
module Conf;
import Lib;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  public static async method Take(): Task<int>
    using var b := new Bx();
    _ := await b.Value;
    return 0;
  end Take;
end Program;
