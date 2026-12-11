//! case: s28_9_9615
//! doc: spec
//! section: 28.9
//! title: a function value pushed to a Stack<Object> stays callable after the producing local ends
//! rule: the type's lifetime is managed by the runtime without user involvement.
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 2
//! notes: Harvested from rev-m100 (probe stack_object_fn_survives_producer). Function values are
//!   runtime-managed (28.9); a collection slot holding one is a shared-reference slot
//!   (28.11).
module Conf;
// trace: Push stores f; the producing local's scope ends, disposing nothing; Pop returns the same
//   runtime-managed closure; calling gives 2.
import System;
import System.Collections;

public class Program
  public static method Main()
    using var st: Stack<Object> := new Stack<Object>();
    do
      var f: () -> int := lambda() => 2;
      st.Push(f);
    end;
    var o := st.Pop();
    Console.WriteLine((o as () -> int)!());
  end Main;
end Program;
