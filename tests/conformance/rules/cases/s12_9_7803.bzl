//! case: s12_9_7803
//! doc: spec
//! section: 12.9
//! title: an unmarked parameter may be the argument of any base parameter
//! rule: Whoever holds an interface can use it as any interface that it extends, just as if a
//!   member had returned that interface, so each extended interface is an output position. An
//!   argument there composes with the variance of the base's parameter
//! cites: 12.9
//! expect: accept
//! issue: 11383
module Conf;

public interface IHold<T>
  method Put(x: T);
end IHold;

public interface IProducer<out T>
  method Get(): T;
end IProducer;

public interface ISink<in T>
  method Take(x: T);
end ISink;

public interface IAll<T>: IHold<T>, IProducer<T>, ISink<T>
end IAll;
