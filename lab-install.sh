#!/bin/zsh
# 빌드하고 새 시험용 부품 폴더(comp-lab.N)에 로컬 빌드로 등록한 뒤 comp-lab이 그것을 가리키게 한다. 설치된 Strata는 건드리지 않는다
# lab-install.sh 엔진버전. 바탕이 되는 공식 엔진은 .deps/official-버전/x (준비는 qfn38/engine-update/2-build.sh)
cd ${0:h}; V=${1:?엔진 버전. 예: 0.1.93}; O=$PWD/.deps/official-$V/x; B=lab-build-$V; [[ -x $O/strata && -d $B ]] || { echo "공식 엔진 $V 묶음이나 $B 폴더가 없음"; exit 1; }
nice -n 10 .venv-build/bin/ninja -C build -j 8 strata 2>&1 | grep -E 'error|FAILED' && exit 1
strings build/strata | grep -q "^$V-lab-metal\$" || { echo "빌드한 엔진의 버전이 $V-lab이 아님"; exit 1; }
cp build/strata $B/strata; python3 -c "import json;p='$B/BUILD.json';d=json.load(open(p));d['source']='local lab build $(git describe --always --dirty --exclude='*')';json.dump(d,open(p,'w'))"
R=~/.local/share/strata/components; N=$V-macos-arm64-metal; i=1; while [[ -e comp-lab.$i ]]; do i=$((i+1)); done; D=comp-lab.$i; mkdir -p $D/engine; ln -s $R/control $D/control; ln -s $R/shapes $D/shapes; cp -Rc $O $D/engine/$N
STRATA_COMPONENTS_DIR=$PWD/$D ~/.local/bin/strata components add-build $PWD/$B 2>&1 | head -1 | cut -c1-200
cmp build/strata $D/engine/$N-local/strata && ln -sfn $D comp-lab && echo "등록 확인: $D"
