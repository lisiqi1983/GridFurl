// Synthetic weather over an imaginary mountain range. The same function
// runs in the builder and in the offline viewer to reconstruct a reference.
export const dimensions = [129, 241, 24];

export function makeField() {
  const [h,w,t]=dimensions, out=new Float32Array(h*w*t);
  const {sin,cos,exp,PI}=Math;
  for(let i=0;i<h;i++) for(let j=0;j<w;j++) {
    const x=j/(w-1)*2-1, y=1-i/(h-1)*2;
    const ridge=x-.19*sin(3.8*y)-.05*cos(8*y+.4)+.33;
    const relief=exp(-11*ridge*ridge-1.5*(y-.15)**2)*(15+3*cos(7*y+3*x)+1.8*sin(8*x-3*y))+
      7*exp(-16*(x-.43)**2-11*(y+.25)**2) + 4*exp(-36*(x+.78)**2-8*(y+.7)**2);
    const detail=.53*sin(21*x+7*y)+.38*cos(15*y-11*x)+.21*sin(41*x-33*y)*cos(6*x+12*y);
    for(let k=0;k<t;k++) {
      const a=(k-14)*PI/12;
      const heat=4.4*cos(a+.35*x-.1*y)+.65*cos(2*a+1.1*y);
      const wave=3.6*sin(3.7*x+2*y+.6*a)+2.2*cos(4*y-5*x-1.4*a);
      const cell=exp(-9*(x-.45*cos(a)-.1)**2-7*(y-.34*sin(a)+.21)**2);
      out[(i*w+j)*t+k]=20+6*x-6.5*y-relief+heat+wave+3*cell+detail;
    }
  }
  return out;
}
