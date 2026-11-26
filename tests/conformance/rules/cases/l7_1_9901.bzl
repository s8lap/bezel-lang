//! case: l7_1_9901
//! doc: stdlib
//! section: 7.1
//! title: assigning the writable Position of a FileStream, by `:=` and `++`, is
//!   admitted
//! rule: public abstract property Position: long;
//! cites: 7.1, 7.2
//! expect: run
//! stdout: ok
//! notes: Harvested from the #9393 review (r43-rev-m186-9393, probe
//!   a01_position_writable_all_spellings). Accepting twin of l7_1_9900 and
//!   l7_2_9900. Only `:=` and `++` are kept: `Position += 2` and a Stream-typed
//!   `Position := 1` still hit the open #4045 gap. The method is never called, so
//!   no file is touched.
module Conf;

import System;
import System.IO;

public class Program
  public static method Seek5(st: FileStream)
    st.Position := 5;
    st.Position++;
  end Seek5;

  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
