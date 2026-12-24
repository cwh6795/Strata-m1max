#!/bin/zsh
# 빌드하고 새 시험용 부품 폴더(comp-lab.N)에 로컬 빌드로 등록한 뒤 comp-lab이 그것을 가리키게 한다. 설치된 Strata는 건드리지 않는다
cd ${0:h}; nice -n 10 .venv-build/bin/ninja -C build -j 6 strata 2>&1 | grep -E 'error|FAILED' && exit 1
cp build/strata lab-build/strata; python3 -c "import json;p='lab-build/BUILD.json';d=json.load(open(p));d['source']='local lab build $(git describe --always --dirty)';json.dump(d,open(p,'w'))"
R=~/.local/share/strata/components; N=0.1.91-macos-arm64-metal; i=1; while [[ -e comp-lab.$i ]]; do i=$((i+1)); done; D=comp-lab.$i; mkdir -p $D/engine; ln -s $R/control $D/control; ln -s $R/shapes $D/shapes; cp -Rc $R/engine/$N $D/engine/
STRATA_COMPONENTS_DIR=$PWD/$D ~/.local/bin/strata components add-build $PWD/lab-build 2>&1 | head -1 | cut -c1-200
cmp build/strata $D/engine/$N-local/strata && ln -sfn $D comp-lab && echo "등록 확인: $D"
