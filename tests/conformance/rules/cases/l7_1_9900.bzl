//! case: l7_1_9900
//! doc: stdlib
//! section: 7.1
//! title: assigning the read-only Length of a FileStream is rejected
//! rule: public abstract readonly property Length: long;
//! cites: 7.1, 7.2, 23.3
//! expect: reject
//! diagnostic: read-only
//! notes: Harvested from the #9393 review (r43-rev-m186-9393, probe
//!   r04_stream_nullable_and_increment). Rewritten with a plain non-null
//!   receiver, so the only error ground is the store; the file is never created
//!   because the program is rejected. The accepting twins are l7_1_9901 and
//!   s2_3_9910. The wording is reported, not gated.
module Conf;

import System;
import System.IO;

public class Program
  public static method Main()
    using var st := new FileStream("conf_9393.bin", FileMode.Create);
    st.Length := 3;
  end Main;
end Program;
