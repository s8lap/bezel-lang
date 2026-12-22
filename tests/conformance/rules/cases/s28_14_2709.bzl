//! case: s28_14_2709
//! doc: spec
//! section: 28.14
//! title: an owned-return instance method may not return a constructed holder of its scoped callback
//! rule: an instance or extension method whose return is `owned`: both the receiver and the returned object
//! cites: 28.14
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
module Conf;

public class Button
  private scoped _on: () -> ();
  public constructor(scoped on: () -> ())
    _on := on;
  end constructor;
  public method Click()
    _on();
  end Click;
end Button;

public class Factory
  public method Make(scoped on: () -> ()): owned Button => new Button(on);
end Factory;
